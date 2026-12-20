#include "database_writable.h"
#include "database_writable_catalog.h"
#include "database_wal_codec.h"
#include "portable/gx_heap_page_builder.h"
#include "portable/gx_page_codec.h"
#include "portable/gx_recovered_pages.h"
#include "portable/gx_wal_page_image.h"
#include "portable/gx_wal_record.h"

#ifdef _MSC_VER
#include <intrin.h>
#endif

namespace gxos { namespace db {
namespace {
class Admission {
public:
    explicit Admission(bool& flag) : _flag(flag), _held(false) {
#ifdef _MSC_VER
        _held = _InterlockedExchange8(reinterpret_cast<volatile char*>(&flag), 1) == 0;
#else
        _held = !__atomic_test_and_set(&flag, __ATOMIC_ACQUIRE);
#endif
    }
    ~Admission() {
        if (!_held) return;
#ifdef _MSC_VER
        _InterlockedExchange8(reinterpret_cast<volatile char*>(&_flag), 0);
#else
        __atomic_clear(&_flag, __ATOMIC_RELEASE);
#endif
    }
    bool held() const { return _held; }
private:
    bool& _flag;
    bool _held;
};
DbResult busy() { return DbResult::error(DbStatus::Busy, "session is in use"); }
DbResult io(const char* what) { return DbResult::error(DbStatus::IoError, what); }
DbResult space() { return DbResult::error(DbStatus::NoSpace, "allocator exhausted"); }
DbResult corrupt(const char* what) { return DbResult::error(DbStatus::CorruptPage, what); }
void copyBytes(uint8_t* d, const uint8_t* s, size_t n) {
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
}
void zeroBytes(uint8_t* d, size_t n) { for (size_t i = 0; i < n; ++i) d[i] = 0; }
bool makeWalPath(const char* path, char* out) {
    if (!path || !*path) return false;
    size_t n = 0, dot = 0, slash = 0;
    while (n < kWritablePathBytes && path[n]) {
        if (path[n] == '/') slash = n + 1;
        else if (path[n] == '\\') slash = n + 1;
        else if (path[n] == '.') dot = n;
        ++n;
    }
    if (n == kWritablePathBytes) return false;
    size_t base = dot > slash ? dot : n;
    if (base + 6 > kWritablePathBytes) return false;
    for (size_t i = 0; i < base; ++i) out[i] = path[i];
    const char suffix[] = ".gxwal";
    for (size_t i = 0; i < sizeof(suffix); ++i) out[base + i] = suffix[i];
    return true;
}
struct RowSource { const uint8_t* data; size_t size; };
GxStatus oneRow(const void* opaque, size_t i, const uint8_t** data, size_t* size) {
    if (!opaque || i || !data || !size) return GxStatus::InvalidArgument;
    const RowSource* row = static_cast<const RowSource*>(opaque);
    *data = row->data; *size = row->size;
    return GxStatus::Ok;
}
}

WritableDatabase::WritableDatabase(const NativeDatabaseFileApi& api, const GxAllocator& allocator)
    : _api(api), _allocator(allocator), _db(api), _wal(api), _header(),
      _catalog{}, _working{}, _pages{}, _scratch{}, _payload{}, _row{}, _record{},
      _walOffset(0), _generation(1), _lastTx(0), _nextPage(0), _open(false),
      _active(false), _catalogDirty(false), _failed(false), _recoveryRequired(false),
      _needsCheckpoint(false), _busy(false), _walPath{} {}

WritableDatabase::~WritableDatabase() { (void)release(); }

DbResult WritableDatabase::release() {
    const int32_t w = _wal.close();
    const int32_t d = _db.close();
    gxTransactionPageOverlayDestroy(&_pages);
    gxArrayDestroy(&_scratch); gxArrayDestroy(&_payload);
    gxArrayDestroy(&_row); gxArrayDestroy(&_record);
    _open = _active = _catalogDirty = _failed = _recoveryRequired = _needsCheckpoint = false;
    _walOffset = _lastTx = _nextPage = 0; _generation = 1;
    return w != nativeCode(NativeFileStatus::Ok) || d != nativeCode(NativeFileStatus::Ok)
        ? io("file close failed") : DbResult::ok();
}

DbResult WritableDatabase::initializeScratch() {
    const uint32_t ps = _header.pageSize;
    if (gxArrayInit(&_scratch, &_allocator, 1, ps) != GxStatus::Ok ||
        gxArrayInit(&_payload, &_allocator, 1, ps) != GxStatus::Ok ||
        gxArrayInit(&_row, &_allocator, 1, kMaxRowBytes) != GxStatus::Ok ||
        gxArrayInit(&_record, &_allocator, 1, ps + kSqlWalMaximumPayload + 20) != GxStatus::Ok ||
        gxArrayResize(&_scratch, ps) != GxStatus::Ok) return space();
    return DbResult::ok();
}

DbResult WritableDatabase::create(const char* path, uint32_t ps, const uint8_t id[16],
                                  uint64_t time) {
    Admission guard(_busy); if (!guard.held()) return busy();
    return start(path, true, ps, id, time);
}
DbResult WritableDatabase::open(const char* path) {
    Admission guard(_busy); if (!guard.held()) return busy();
    return start(path, false, 0, nullptr, 0);
}

DbResult WritableDatabase::start(const char* path, bool creating, uint32_t ps,
                                 const uint8_t* id, uint64_t time) {
    if (_open || _db.isOpen() || _wal.isOpen())
        return DbResult::error(DbStatus::AlreadyExists, "session already open");
    if (!_db.complete() || !_allocator.allocate || !_allocator.deallocate ||
        !makeWalPath(path, _walPath))
        return DbResult::error(DbStatus::InvalidArgument, "invalid provider, allocator or path");
    if (writableNamesEqual(path, _walPath))
        return DbResult::error(DbStatus::InvalidArgument, "database and WAL paths must differ");
    if (creating) {
        if (!id || !isSupportedPageSize(ps))
            return DbResult::error(DbStatus::InvalidArgument, "invalid database identity or page size");
        bool nonzero = false;
        for (size_t i = 0; i < 16; ++i) nonzero |= id[i] != 0;
        if (!nonzero) return DbResult::error(DbStatus::InvalidArgument, "zero database identity");
        uint8_t exists = 0;
        if (_api.exists(path, &exists) != nativeCode(NativeFileStatus::Ok)) return io("database lookup failed");
        if (exists) return DbResult::error(DbStatus::AlreadyExists, "database exists");
        if (_api.exists(_walPath, &exists) != nativeCode(NativeFileStatus::Ok)) return io("WAL lookup failed");
        if (exists) return DbResult::error(DbStatus::AlreadyExists, "WAL exists");
    }
    int32_t code = _db.open(path, creating ? NativeFileOpenMode::Create : NativeFileOpenMode::ReadWrite, false);
    if (code != nativeCode(NativeFileStatus::Ok))
        return code == nativeCode(NativeFileStatus::NotFound)
            ? DbResult::error(DbStatus::NotDatabase, "database not found") : io("database open failed");
    DbResult r;
    if (creating) {
        _header = DatabaseHeader::makeDefault(ps, id, time);
    } else {
        uint8_t h[kHeaderSize];
        if (!_db.readAt(0, h, sizeof(h))) r = io("database header read failed");
        else r = DatabaseHeader::parse(h, sizeof(h), _header);
    }
    if (r.isOk()) r = initializeScratch();
    if (r.isOk() && creating) {
        uint8_t root[kCatalogRootHeaderSize] = {};
        storeLe32(root, kCatalogMagic); storeLe16(root + 4, kCatalogVersion); storeLe32(root + 12, 1);
        if (gxDatabasePageEncode(_scratch.data, ps, kBootstrapPageId,
                static_cast<uint16_t>(PageType::Catalog), 0, 0, root, sizeof(root)) != GxStatus::Ok)
            r = corrupt("bootstrap encoding failed");
        else if (!_db.writeAt(ps, _scratch.data, ps)) r = io("bootstrap write failed");
        if (r.isOk()) {
            zeroBytes(_scratch.data, ps); _header.serialize(_scratch.data);
            if (!_db.writeAt(0, _scratch.data, ps) || !_db.flush()) r = io("database creation sync failed");
        }
    }
    if (r.isOk()) r = openWal(creating);
    if (r.isOk()) r = recover();
    if (r.isOk()) r = loadCatalog();
    if (r.isOk() && _needsCheckpoint) r = checkpoint();
    if (!r.isOk()) {
        const bool ownWal = creating && _wal.isOpen();
        (void)release();
        if (creating) {
            if (ownWal) (void)_api.remove(_walPath);
            (void)_api.remove(path);
        }
        return r;
    }
    _open = true;
    return DbResult::ok();
}

DbResult WritableDatabase::openWal(bool creating) {
    uint8_t exists = 0;
    if (_api.exists(_walPath, &exists) != nativeCode(NativeFileStatus::Ok)) return io("WAL lookup failed");
    if (creating && exists) return DbResult::error(DbStatus::AlreadyExists, "WAL exists");
    if (!exists && !creating) {
        // Validate the base before creating a new sidecar.
        uint64_t size = 0;
        if (_db.getSize(size) != nativeCode(NativeFileStatus::Ok)) return io("database size failed");
        if (size % _header.pageSize || size < _header.pageCount * static_cast<uint64_t>(_header.pageSize))
            return DbResult::error(DbStatus::RecoveryRequired, "database extent requires WAL");
        DbResult r = loadCatalog(); if (!r.isOk()) return r;
    }
    int32_t code = _wal.open(_walPath, exists ? NativeFileOpenMode::ReadWrite : NativeFileOpenMode::Create, false);
    if (code != nativeCode(NativeFileStatus::Ok)) return io("WAL open failed");
    if (!exists) {
        uint8_t h[kSqlWalHeaderSize];
        encodeSqlWalHeader(h, _header.pageSize, _header.databaseId, 1, 0);
        if (!_wal.writeAt(0, h, sizeof(h)) || !_wal.truncateTo(sizeof(h)) || !_wal.flush())
            return io("WAL creation failed");
    }
    return DbResult::ok();
}

DbResult WritableDatabase::loadCatalog() {
    DbResult r = readPage(_header.rootPageId);
    if (!r.isOk()) return r;
    GxDatabasePageInfo info = {};
    if (gxDatabasePageInspect(_scratch.data, _header.pageSize, _header.pageSize,
                              _header.rootPageId, &info) != GxStatus::Ok ||
        info.pageType != static_cast<uint16_t>(PageType::Catalog)) return corrupt("invalid catalog page");
    return decodeWritableCatalog(_scratch.data + kPageHeaderSize, info.payloadSize,
                                 _header.pageCount, _catalog);
}

DbResult WritableDatabase::readPage(uint64_t id) {
    const uint64_t limit = _active ? _nextPage : _header.pageCount;
    if (!id || id >= limit) return DbResult::error(DbStatus::OutOfBounds, "page outside database");
    if (_active) {
        bool found = false; size_t index = 0;
        if (gxTransactionPageOverlayFind(&_pages, id, &found, &index) != GxStatus::Ok)
            return corrupt("invalid transaction page index");
        if (found) {
            const GxTransactionPageEntry* p = gxTransactionPageOverlayAt(&_pages, index);
            if (!p || !p->image) return corrupt("missing transaction page");
            copyBytes(_scratch.data, p->image, _header.pageSize);
            return DbResult::ok();
        }
    }
    if (!_db.readAt(id * static_cast<uint64_t>(_header.pageSize), _scratch.data, _header.pageSize))
        return io("database page read failed");
    GxDatabasePageInfo info = {};
    if (gxDatabasePageInspect(_scratch.data, _header.pageSize, _header.pageSize, id, &info) != GxStatus::Ok)
        return corrupt("invalid database page");
    return DbResult::ok();
}

DbResult WritableDatabase::stage(uint64_t id, PageType type, const uint8_t* p, size_t size) {
    bool replaced = false;
    GxStatus s = gxTransactionPageOverlayStage(&_pages, id, static_cast<uint16_t>(type),
                                               0, 0, p, size, &replaced);
    if (s == GxStatus::Ok) return DbResult::ok();
    return s == GxStatus::OutOfMemory ? space() :
        DbResult::error(DbStatus::TransactionTooLarge, "transaction page limit exceeded");
}
DbResult WritableDatabase::requireTransaction() const {
    if (!_open) return DbResult::error(DbStatus::NotOpen, "database is closed");
    if (_recoveryRequired) return DbResult::error(DbStatus::RecoveryRequired, "reopen required");
    if (!_active) return DbResult::error(DbStatus::NoActiveTransaction, "no active transaction");
    if (_failed) return DbResult::error(DbStatus::CommitFailed, "rollback required");
    return DbResult::ok();
}
DbResult WritableDatabase::begin() {
    Admission guard(_busy); if (!guard.held()) return busy();
    if (!_open) return DbResult::error(DbStatus::NotOpen, "database is closed");
    if (_recoveryRequired) return DbResult::error(DbStatus::RecoveryRequired, "reopen required");
    if (_active) return DbResult::error(DbStatus::TransactionAlreadyActive, "writer already active");
    if (_lastTx == UINT64_MAX) return DbResult::error(DbStatus::TransactionTooLarge, "transaction id exhausted");
    if (_needsCheckpoint && _walOffset >= 16ull * 1024 * 1024) {
        DbResult r = checkpoint();
        if (!r.isOk()) { _recoveryRequired = true; return r; }
    }
    if (gxTransactionPageOverlayInit(&_pages, &_allocator, _header.pageSize,
                                     kWritableTransactionPages) != GxStatus::Ok) {
        gxTransactionPageOverlayDestroy(&_pages); return space();
    }
    _working = _catalog; _nextPage = _header.pageCount;
    _active = true; _catalogDirty = _failed = false;
    return DbResult::ok();
}
WritableTable* WritableDatabase::findTable(const char* name) {
    WritableCatalog& c = _active ? _working : _catalog;
    for (uint32_t i = 0; i < c.count; ++i)
        if (writableNamesEqual(c.tables[i].name, name)) return &c.tables[i];
    return nullptr;
}
DbResult WritableDatabase::createTable(const char* name, const WritableColumn* cols,
                                       size_t count, uint32_t& id) {
    Admission guard(_busy); if (!guard.held()) return busy();
    DbResult r = requireTransaction(); if (!r.isOk()) return r;
    size_t n = 0;
    if (!writableName(name, n) || !cols || !count || count > kWritableColumns)
        return DbResult::error(DbStatus::InvalidArgument, "invalid table definition");
    if (findTable(name)) return DbResult::error(DbStatus::AlreadyExists, "table exists");
    if (_working.count == kWritableTables || _working.nextId == UINT32_MAX)
        return space();
    WritableTable t = {}; t.id = _working.nextId; t.schemaVersion = 1;
    t.columnCount = static_cast<uint32_t>(count);
    for (size_t i = 0; i < n; ++i) t.name[i] = name[i];
    for (size_t i = 0; i < count; ++i) {
        if (!writableName(cols[i].name, n) || cols[i].type < 1 || cols[i].type > 6)
            return DbResult::error(DbStatus::InvalidArgument, "invalid column");
        for (size_t j = 0; j < i; ++j)
            if (writableNamesEqual(cols[i].name, cols[j].name))
                return DbResult::error(DbStatus::AlreadyExists, "duplicate column");
        t.columns[i] = cols[i];
    }
    _working.tables[_working.count++] = t; ++_working.nextId;
    r = encodeWritableCatalog(_working, _header.pageSize, _payload);
    if (!r.isOk()) { --_working.count; --_working.nextId; return r; }
    id = t.id; _catalogDirty = true;
    return DbResult::ok();
}
DbResult WritableDatabase::saveCatalog() {
    DbResult r = encodeWritableCatalog(_working, _header.pageSize, _payload);
    return r.isOk() ? stage(_header.rootPageId, PageType::Catalog, _payload.data, _payload.size) : r;
}

namespace {
DbResult heapInfo(const uint8_t* p, size_t cap, uint64_t& next, uint32_t& slots) {
    if (cap < kHeapHeaderSize || loadLe32(p) != kHeapMagic || loadLe16(p + 4) != kHeapVersion)
        return corrupt("invalid heap header");
    slots = loadLe32(p + 16); const uint32_t end = loadLe32(p + 20);
    if (slots > (cap - kHeapHeaderSize) / 8 || end < kHeapHeaderSize ||
        end > cap - static_cast<size_t>(slots) * 8) return corrupt("invalid heap slots");
    for (uint32_t i = 0; i < slots; ++i) {
        const size_t at = cap - (static_cast<size_t>(i) + 1) * 8;
        const uint32_t off = loadLe32(p + at), len = loadLe32(p + at + 4);
        if (off < kHeapHeaderSize || off > end || len > end - off || len < 8)
            return corrupt("invalid heap row extent");
    }
    next = loadLe64(p + 8);
    return DbResult::ok();
}
DbResult decodeRowFields(const uint8_t* p, size_t len, const WritableTable& table,
                         SqlRowField* out) {
    const size_t count = table.columnCount, bitmap = (count + 7) / 8;
    if (len < 8 + bitmap || loadLe32(p) != len || loadLe16(p + 4) != count || loadLe16(p + 6))
        return corrupt("invalid row header");
    SqlRowField fields[kWritableColumns] = {};
    size_t at = 8 + bitmap;
    for (size_t i = 0; i < count; ++i) {
        SqlRowField& f = fields[i]; f.type = table.columns[i].type;
        f.isNull = (p[8 + i / 8] & (1u << (i % 8))) != 0;
        if (f.isNull) {
            if (!table.columns[i].nullable) return corrupt("NULL in required column");
            continue;
        }
        const size_t width = f.type == 1 ? 1 : f.type == 2 ? 4 : f.type <= 4 ? 8 : 0;
        if (!width) continue;
        if (width > len - at) return corrupt("truncated fixed field");
        f.bits = width == 1 ? p[at] : width == 4 ? loadLe32(p + at) : loadLe64(p + at);
        if (f.type == 1 && f.bits > 1) return corrupt("invalid boolean");
        at += width;
    }
    size_t lengths[kWritableColumns] = {};
    for (size_t i = 0; i < count; ++i) {
        if (fields[i].isNull || fields[i].type <= 4) continue;
        if (len - at < 4) return corrupt("truncated variable lengths");
        lengths[i] = loadLe32(p + at); at += 4;
    }
    for (size_t i = 0; i < count; ++i) {
        if (fields[i].isNull || fields[i].type <= 4) continue;
        if (lengths[i] > len - at) return corrupt("truncated variable field");
        fields[i].bytes = p + at; fields[i].length = lengths[i]; at += lengths[i];
    }
    if (at != len) return corrupt("unexpected row bytes");
    for (size_t i = 0; i < count; ++i) out[i] = fields[i];
    return DbResult::ok();
}
}

DbResult WritableDatabase::insert(const char* name, const SqlRowField* fields, size_t count) {
    Admission guard(_busy); if (!guard.held()) return busy();
    DbResult r = requireTransaction(); if (!r.isOk()) return r;
    WritableTable* t = findTable(name);
    if (!t || !fields || count != t->columnCount)
        return DbResult::error(DbStatus::InvalidArgument, "invalid table or row");
    if (t->rowCount == UINT64_MAX) return space();
    for (size_t i = 0; i < count; ++i)
        if ((!fields[i].isNull && fields[i].type != t->columns[i].type) ||
            (fields[i].isNull && !t->columns[i].nullable))
            return DbResult::error(DbStatus::InvalidArgument, "row type or nullability mismatch");
    size_t length = 0;
    r = encodeSqlRow(fields, count, nullptr, 0, length); if (!r.isOk()) return r;
    const uint32_t ps = _header.pageSize;
    const size_t cap = ps - kPageHeaderSize;
    if (length > cap - kHeapHeaderSize - 8)
        return DbResult::error(DbStatus::NoSpace, "row exceeds heap page capacity");
    if (gxArrayResize(&_row, length) != GxStatus::Ok) return space();
    r = encodeSqlRow(fields, count, _row.data, _row.size, length); if (!r.isOk()) return r;

    uint64_t tail = t->firstPage, next = 0;
    uint32_t slots = 0;
    if (t->pageCount) {
        for (uint32_t i = 0; i < t->pageCount; ++i) {
            r = readPage(tail); if (!r.isOk()) return r;
            if (loadLe16(_scratch.data + page_offset::PageType) != static_cast<uint16_t>(PageType::Data) ||
                loadLe32(_scratch.data + page_offset::PayloadSize) != cap)
                return corrupt("invalid heap page type");
            r = heapInfo(_scratch.data + kPageHeaderSize, cap, next, slots);
            if (!r.isOk()) return r;
            if (i + 1 == t->pageCount) {
                if (next) return corrupt("heap chain exceeds catalog count");
            } else {
                if (!next) return corrupt("heap chain shorter than catalog count");
                tail = next;
            }
        }
        GxStatus s = gxHeapPageAppendPrepare(&_payload, ps, _scratch.data + kPageHeaderSize,
                                              cap, _row.data, length);
        if (s == GxStatus::Ok) {
            r = stage(tail, PageType::Data, _payload.data, _payload.size);
            if (!r.isOk()) { _failed = true; return r; }
            ++t->rowCount; _catalogDirty = true; return DbResult::ok();
        }
        if (s != GxStatus::ResourceLimit) return s == GxStatus::OutOfMemory ? space() : corrupt("invalid heap append");
    } else if (tail) return corrupt("invalid empty heap");

    if (_nextPage >= kMaxPageCount || t->pageCount == UINT32_MAX) return space();
    const uint64_t fresh = _nextPage;
    RowSource row = {_row.data, length};
    GxHeapPageRowSource source = {&row, 1, oneRow};
    GxStatus s = gxHeapPagePrepare(&_payload, ps, 0, &source);
    if (s != GxStatus::Ok) return s == GxStatus::OutOfMemory ? space() : corrupt("heap preparation failed");
    r = stage(fresh, PageType::Data, _payload.data, _payload.size);
    if (!r.isOk()) { _failed = true; return r; }
    if (tail) {
        // The prior tail is still in scratch. Stage its link after the new page.
        storeLe64(_scratch.data + kPageHeaderSize + 8, fresh);
        r = stage(tail, PageType::Data, _scratch.data + kPageHeaderSize, cap);
        if (!r.isOk()) { _failed = true; return r; }
    } else t->firstPage = fresh;
    ++_nextPage; ++t->pageCount; ++t->rowCount; _catalogDirty = true;
    return DbResult::ok();
}

DbResult WritableDatabase::describe(const char* name, WritableTable& out) {
    Admission guard(_busy); if (!guard.held()) return busy();
    if (!_open) return DbResult::error(DbStatus::NotOpen, "database is closed");
    if (_recoveryRequired) return DbResult::error(DbStatus::RecoveryRequired, "reopen required");
    WritableTable* t = findTable(name);
    if (!t) return DbResult::error(DbStatus::InvalidArgument, "table not found");
    out = *t; return DbResult::ok();
}
DbResult WritableDatabase::readRow(const char* name, uint64_t ordinal, SqlRowField* fields,
                                   size_t capacity, size_t& count) {
    Admission guard(_busy); if (!guard.held()) return busy();
    count = 0;
    if (!_open) return DbResult::error(DbStatus::NotOpen, "database is closed");
    if (_recoveryRequired) return DbResult::error(DbStatus::RecoveryRequired, "reopen required");
    WritableTable* t = findTable(name);
    if (!t || !fields) return DbResult::error(DbStatus::InvalidArgument, "invalid table or output");
    count = t->columnCount;
    if (capacity < count) return DbResult::error(DbStatus::NoSpace, "row output too small");
    if (ordinal >= t->rowCount) return DbResult::error(DbStatus::OutOfBounds, "row not found");
    const size_t cap = _header.pageSize - kPageHeaderSize;
    uint64_t page = t->firstPage;
    for (uint32_t i = 0; i < t->pageCount; ++i) {
        DbResult r = readPage(page); if (!r.isOk()) return r;
        if (loadLe16(_scratch.data + page_offset::PageType) != static_cast<uint16_t>(PageType::Data) ||
            loadLe32(_scratch.data + page_offset::PayloadSize) != cap) return corrupt("invalid heap page type");
        const uint8_t* p = _scratch.data + kPageHeaderSize;
        uint64_t next = 0; uint32_t slots = 0;
        r = heapInfo(p, cap, next, slots); if (!r.isOk()) return r;
        if (ordinal < slots) {
            const size_t at = cap - (static_cast<size_t>(ordinal) + 1) * 8;
            return decodeRowFields(p + loadLe32(p + at), loadLe32(p + at + 4), *t, fields);
        }
        ordinal -= slots; page = next;
    }
    return corrupt("catalog row count exceeds heap rows");
}
DbResult WritableDatabase::rollback() {
    Admission guard(_busy); if (!guard.held()) return busy();
    if (!_active) return DbResult::error(DbStatus::NoActiveTransaction, "no active transaction");
    gxTransactionPageOverlayDestroy(&_pages);
    _active = _failed = _catalogDirty = false; _nextPage = 0;
    return DbResult::ok();
}

DbResult WritableDatabase::appendBytes(const uint8_t* data, size_t size) {
    if (_walOffset > kSqlWalMaximumBytes || size > kSqlWalMaximumBytes - _walOffset)
        return DbResult::error(DbStatus::TransactionTooLarge, "WAL size limit exceeded");
    if (!_wal.writeAt(_walOffset, data, size)) return io("WAL write failed");
    _walOffset += size; return DbResult::ok();
}
DbResult WritableDatabase::appendRecord(uint8_t type, uint64_t id, const uint8_t* p, uint32_t size) {
    GxStatus s = gxWalRecordEncode(&_record, type, id, p, size, kSqlWalMaximumPayload);
    if (s != GxStatus::Ok) return s == GxStatus::OutOfMemory ? space() :
        DbResult::error(DbStatus::InvalidArgument, "WAL encoding failed");
    return appendBytes(_record.data, _record.size);
}
class WritableDatabase::Writer : public CommitWalWriter {
public:
    explicit Writer(WritableDatabase& db) : _db(db) {}
    DbResult begin(uint64_t id) override { return _db.appendRecord(1, id, nullptr, 0); }
    DbResult page(uint64_t id, uint64_t pageId, const uint8_t* p, size_t size) override {
        GxStatus s = gxWalPageImageRecordEncodeImage(&_db._record, id, pageId, p, size,
                                                      _db._header.pageSize, kSqlWalMaximumPayload);
        if (s != GxStatus::Ok) return s == GxStatus::OutOfMemory ? space() : corrupt("invalid WAL page");
        return _db.appendBytes(_db._record.data, _db._record.size);
    }
    DbResult header(uint64_t id, const DatabaseHeader& h) override {
        uint8_t p[kHeaderSize]; h.serialize(p); return _db.appendRecord(3, id, p, sizeof(p));
    }
    DbResult commit(uint64_t id) override { return _db.appendRecord(4, id, nullptr, 0); }
    DbResult sync() override { return _db._wal.flush() ? DbResult::ok() : io("WAL sync failed"); }
private:
    WritableDatabase& _db;
};
DbResult WritableDatabase::commit() {
    Admission guard(_busy); if (!guard.held()) return busy();
    DbResult r = requireTransaction(); if (!r.isOk()) return r;
    if (_catalogDirty) {
        r = saveCatalog();
        if (!r.isOk()) { _failed = true; return r; }
    }
    DatabaseHeader h = _header; h.pageCount = _nextPage;
    const uint64_t id = _lastTx + 1;
    Writer writer(*this);
    r = writeCommitWal(writer, id, _pages, h.pageCount != _header.pageCount ? &h : nullptr, h.pageSize);
    // Even a failed append or barrier can have persisted a complete COMMIT.
    // Retain the WAL and require a new session to determine the outcome.
    if (!r.isOk()) _recoveryRequired = true;
    if (r.isOk()) {
        for (size_t i = 0; i < gxTransactionPageOverlayCount(&_pages); ++i) {
            const GxTransactionPageEntry* p = gxTransactionPageOverlayAt(&_pages, i);
            if (!p || !p->image || !_db.writeAt(p->pageId * static_cast<uint64_t>(h.pageSize), p->image, h.pageSize)) {
                r = io("database page publication failed"); break;
            }
        }
        if (r.isOk() && h.pageCount != _header.pageCount) {
            zeroBytes(_scratch.data, h.pageSize); h.serialize(_scratch.data);
            if (!_db.writeAt(0, _scratch.data, h.pageSize)) r = io("database header publication failed");
        }
        if (r.isOk() && !_db.flush()) r = io("database sync failed");
        if (!r.isOk()) _recoveryRequired = true;
    }
    if (r.isOk()) {
        _header = h; _catalog = _working; _lastTx = id; _needsCheckpoint = true;
    }
    gxTransactionPageOverlayDestroy(&_pages);
    _active = _catalogDirty = _failed = false;
    return r.isOk() ? r : DbResult::error(DbStatus::CommitFailed, "commit outcome requires recovery");
}

struct WritableDatabase::Recovery {
    WritableDatabase& db;
    DatabaseHeader effective, image;
    GxRecoveredPageCollection pages;
    GxArray coverage;
    uint64_t physicalFloor, current, previous, highest, headerCount;
    uint32_t records;
    bool active, hasHeader, replay;
    Recovery(WritableDatabase& owner, uint64_t floor, bool apply)
        : db(owner), effective(owner._header), image(), pages{}, coverage{},
          physicalFloor(floor), current(0), previous(0), highest(0), headerCount(0),
          records(0), active(false), hasHeader(false), replay(apply) {
        (void)gxArrayInit(&coverage, &db._allocator, 1,
                          static_cast<size_t>(kSqlWalMaximumBytes / effective.pageSize / 8 + 1));
    }
    ~Recovery() { gxRecoveredPagesDestroy(&pages); gxArrayDestroy(&coverage); }
};

bool WritableDatabase::readWal(void* context, uint64_t offset, uint8_t* data, size_t size) {
    return static_cast<NativeFilePort*>(context)->readAt(offset, data, size);
}
GxWalScanStatus WritableDatabase::visitWal(void* context, uint8_t type, uint64_t id,
                                           const uint8_t* data, uint32_t size) {
    Recovery& c = *static_cast<Recovery*>(context);
    const uint32_t ps = c.effective.pageSize;
    if (type == 1) {
        if (c.active || size || !id || (c.previous && id <= c.previous)) return GxWalScanStatus_Corrupt;
        gxRecoveredPagesDestroy(&c.pages);
        GxStatus s = gxRecoveredPagesInit(&c.pages, &c.db._allocator, ps,
            kWritableTransactionPages, static_cast<size_t>(kWritableTransactionPages) * ps);
        if (s != GxStatus::Ok) return GxWalScanStatus_NoSpace;
        c.active = true; c.hasHeader = false; c.current = id; c.records = 0;
        return GxWalScanStatus_Ok;
    }
    if (!c.active || id != c.current) return GxWalScanStatus_Corrupt;
    if (type == 2) {
        if (size != ps + GX_WAL_PAGE_IMAGE_HEADER_SIZE || c.hasHeader ||
            loadLe16(data + 2) || loadLe16(data) != loadLe16(data + 12 + page_offset::PageType))
            return GxWalScanStatus_Corrupt;
        if (++c.records > kWritableTransactionPages) return GxWalScanStatus_ResourceLimit;
        GxStatus s = gxRecoveredPagesRetain(&c.pages, loadLe64(data + 4), data + 12, ps);
        return s == GxStatus::Ok ? GxWalScanStatus_Ok :
            s == GxStatus::OutOfMemory ? GxWalScanStatus_NoSpace : GxWalScanStatus_Corrupt;
    }
    if (type == 3) {
        if (size != kHeaderSize || c.hasHeader) return GxWalScanStatus_Corrupt;
        DbResult r = DatabaseHeader::parse(data, size, c.image);
        if (!r.isOk() || c.image.pageSize != ps || c.image.rootPageId != c.effective.rootPageId)
            return GxWalScanStatus_Corrupt;
        for (size_t i = 0; i < 16; ++i)
            if (c.image.databaseId[i] != c.effective.databaseId[i]) return GxWalScanStatus_Foreign;
        c.hasHeader = true; return GxWalScanStatus_Ok;
    }
    if (type != 4 || size) return GxWalScanStatus_Corrupt;
    if (c.hasHeader) {
        if (c.headerCount && c.image.pageCount < c.headerCount) return GxWalScanStatus_Corrupt;
        c.headerCount = c.image.pageCount;
        if (c.image.pageCount >= c.effective.pageCount) c.effective.pageCount = c.image.pageCount;
    }
    for (const GxRecoveredPage* p = gxRecoveredPagesFirst(&c.pages); p; p = gxRecoveredPageNext(p)) {
        if (!p->pageId || p->pageId >= c.effective.pageCount) return GxWalScanStatus_Corrupt;
        if (!c.replay && p->pageId >= c.physicalFloor) {
            uint64_t bit = p->pageId - c.physicalFloor;
            if (bit / 8 >= c.coverage.maximum) return GxWalScanStatus_ResourceLimit;
            size_t byte = static_cast<size_t>(bit / 8);
            size_t old = c.coverage.size;
            if (byte >= old) {
                if (gxArrayResize(&c.coverage, byte + 1) != GxStatus::Ok) return GxWalScanStatus_NoSpace;
                zeroBytes(c.coverage.data + old, c.coverage.size - old);
            }
            c.coverage.data[byte] |= static_cast<uint8_t>(1u << (bit % 8));
        }
        if (c.replay && !c.db._db.writeAt(p->pageId * static_cast<uint64_t>(ps),
                                          gxRecoveredPageImage(p), ps)) return GxWalScanStatus_IoError;
    }
    c.previous = id; if (id > c.highest) c.highest = id;
    c.active = false; gxRecoveredPagesDestroy(&c.pages);
    return GxWalScanStatus_Ok;
}

DbResult WritableDatabase::recover() {
    uint64_t walSize = 0, dbSize = 0;
    if (_wal.getSize(walSize) != nativeCode(NativeFileStatus::Ok) ||
        _db.getSize(dbSize) != nativeCode(NativeFileStatus::Ok)) return io("file size query failed");
    const uint32_t ps = _header.pageSize;
    if (dbSize < ps) return DbResult::error(DbStatus::RecoveryRequired, "partial database header page");
    if (walSize > kSqlWalMaximumBytes) return DbResult::error(DbStatus::WalCorrupt, "WAL exceeds limit");
    _walOffset = walSize;
    if (walSize >= kSqlWalHeaderSize) {
        uint8_t h[kSqlWalHeaderSize];
        if (!_wal.readAt(0, h, sizeof(h))) return io("WAL header read failed");
        DbResult r = decodeSqlWalHeader(h, ps, _header.databaseId, _generation, _lastTx);
        if (!r.isOk()) return r;
        Recovery check(*this, dbSize / ps, false);
        GxWalScanResult scan = {};
        GxWalScanStatus s = gxWalScanRecords(kSqlWalHeaderSize, walSize, kSqlWalMaximumBytes,
            kSqlWalMaximumPayload, readWal, &_wal, &_allocator, visitWal, &check, &scan);
        if (s != GxWalScanStatus_Ok)
            return s == GxWalScanStatus_IoError ? io("WAL read failed") :
                s == GxWalScanStatus_NoSpace ? space() :
                s == GxWalScanStatus_ResourceLimit
                    ? DbResult::error(DbStatus::TransactionTooLarge, "WAL exceeds profile limits")
                    : DbResult::error(DbStatus::WalCorrupt, "invalid WAL transaction");
        const uint64_t finalCount = check.effective.pageCount;
        if (dbSize % ps && dbSize / ps >= finalCount)
            return DbResult::error(DbStatus::RecoveryRequired, "partial trailing database page");
        if (finalCount > check.physicalFloor) {
            uint64_t missing = finalCount - check.physicalFloor;
            if (missing > static_cast<uint64_t>(check.coverage.size) * 8)
                return DbResult::error(DbStatus::RecoveryRequired, "WAL does not cover missing pages");
            for (uint64_t bit = 0; bit < missing; ++bit)
                if (!(check.coverage.data[static_cast<size_t>(bit / 8)] & (1u << (bit % 8))))
                    return DbResult::error(DbStatus::RecoveryRequired, "WAL page coverage gap");
        }
        if (check.highest) {
            Recovery apply(*this, dbSize / ps, true);
            s = gxWalScanRecords(kSqlWalHeaderSize, walSize, kSqlWalMaximumBytes,
                kSqlWalMaximumPayload, readWal, &_wal, &_allocator, visitWal, &apply, &scan);
            if (s != GxWalScanStatus_Ok) return s == GxWalScanStatus_NoSpace ? space() : io("WAL replay failed");
            if (apply.effective.pageCount != _header.pageCount) {
                zeroBytes(_scratch.data, ps); apply.effective.serialize(_scratch.data);
                if (!_db.writeAt(0, _scratch.data, ps)) return io("recovery header write failed");
            }
            _header = apply.effective;
            if (!_db.flush()) return io("recovery database sync failed");
            if (check.highest > _lastTx) _lastTx = check.highest;
        }
        _needsCheckpoint = walSize != kSqlWalHeaderSize || check.active || scan.incompleteTail;
    } else {
        // No complete WAL header can contain a committed transaction.
        _needsCheckpoint = true;
    }
    if (_db.getSize(dbSize) != nativeCode(NativeFileStatus::Ok)) return io("database size query failed");
    if (dbSize % ps || dbSize < _header.pageCount * static_cast<uint64_t>(ps))
        return DbResult::error(DbStatus::RecoveryRequired, "database extent is incomplete");
    // Check all pages before discarding any recovery evidence.
    for (uint64_t id = 1; _needsCheckpoint && id < _header.pageCount; ++id) {
        if (!_db.readAt(id * static_cast<uint64_t>(ps), _scratch.data, ps)) return io("database validation read failed");
        GxDatabasePageInfo info = {};
        if (gxDatabasePageInspect(_scratch.data, ps, ps, id, &info) != GxStatus::Ok)
            return corrupt("database validation failed");
    }
    return DbResult::ok();
}

DbResult WritableDatabase::checkpoint() {
    if (_generation == UINT64_MAX) return DbResult::error(DbStatus::TransactionTooLarge, "WAL generation exhausted");
    uint8_t h[kSqlWalHeaderSize];
    encodeSqlWalHeader(h, _header.pageSize, _header.databaseId, _generation + 1, _lastTx);
    // Database pages and header have already passed their sync barrier.
    if (!_wal.writeAt(0, h, sizeof(h)) || !_wal.truncateTo(sizeof(h)) || !_wal.flush())
        return io("WAL checkpoint failed");
    ++_generation; _walOffset = sizeof(h); _needsCheckpoint = false;
    return DbResult::ok();
}
DbResult WritableDatabase::close() {
    Admission guard(_busy); if (!guard.held()) return busy();
    if (!_open) return DbResult::ok();
    if (_active) return DbResult::error(DbStatus::TransactionAlreadyActive, "rollback or commit before close");
    DbResult r;
    if (_recoveryRequired) r = DbResult::error(DbStatus::RecoveryRequired, "WAL retained for recovery");
    else if (_needsCheckpoint) r = checkpoint();
    DbResult closed = release();
    return r.isOk() ? closed : r;
}
DbResult WritableDatabase::unsupported() const {
    return DbResult::error(DbStatus::UnsupportedOperation, "operation is outside the writable profile");
}
}} // namespace gxos::db
