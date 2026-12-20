#include "database_writable_catalog.h"
#include "database_utf8.h"

namespace gxos { namespace db {

bool writableName(const char* name, size_t& length) {
    length = 0;
    if (!name || name[0] == '$') return false;
    while (length <= kWritableNameBytes && name[length]) ++length;
    return length > 0 && length <= kWritableNameBytes &&
           isValidUtf8(reinterpret_cast<const uint8_t*>(name), length);
}
bool writableNamesEqual(const char* a, const char* b) {
    if (!a || !b) return false;
    size_t i = 0;
    while (a[i] && a[i] == b[i]) ++i;
    return a[i] == b[i];
}
namespace {
void copyName(char* dest, const uint8_t* src, size_t n) {
    for (size_t i = 0; i < n; ++i) dest[i] = static_cast<char>(src[i]);
    dest[n] = 0;
}
bool validNameBytes(const uint8_t* p, size_t n) {
    if (!n || n > kWritableNameBytes || p[0] == '$' || !isValidUtf8(p, n)) return false;
    for (size_t i = 0; i < n; ++i) if (!p[i]) return false;
    return true;
}
}
DbResult encodeWritableCatalog(const WritableCatalog& c, uint32_t pageSize, GxArray& out) {
    if (!isSupportedPageSize(pageSize) || c.count > kWritableTables || !c.nextId)
        return DbResult::error(DbStatus::InvalidArgument, "invalid writable catalog");
    // SQL2's root serializer reserves one root-header-sized part of the
    // payload capacity when choosing its root record area.
    const size_t cap = pageSize - kPageHeaderSize - kCatalogRootHeaderSize;
    size_t need = kCatalogRootHeaderSize;
    for (uint32_t i = 0; i < c.count; ++i) {
        const WritableTable& t = c.tables[i];
        size_t n = 0;
        if (!writableName(t.name, n) || !t.columnCount || t.columnCount > kWritableColumns)
            return DbResult::error(DbStatus::InvalidArgument, "invalid table metadata");
        need += 40 + n;
        for (uint32_t j = 0; j < t.columnCount; ++j) {
            const WritableColumn& col = t.columns[j];
            if (!writableName(col.name, n) || col.type < 1 || col.type > 6)
                return DbResult::error(DbStatus::InvalidArgument, "invalid column metadata");
            need += 16 + n;
        }
    }
    if (need > cap) return DbResult::error(DbStatus::NoSpace, "catalog root capacity exceeded");
    if (gxArrayResize(&out, cap) != GxStatus::Ok)
        return DbResult::error(DbStatus::NoSpace, "catalog buffer allocation failed");
    uint8_t* p = out.data;
    for (size_t i = 0; i < cap; ++i) p[i] = 0;
    storeLe32(p, kCatalogMagic); storeLe16(p + 4, kCatalogVersion);
    storeLe32(p + 8, c.count); storeLe32(p + 12, c.nextId); storeLe32(p + 24, c.count);
    size_t at = kCatalogRootHeaderSize;
    for (uint32_t i = 0; i < c.count; ++i) {
        const WritableTable& t = c.tables[i];
        size_t n = 0; (void)writableName(t.name, n);
        encodeTablePrefix(p + at, t.id, t.schemaVersion, t.columnCount, t.firstPage,
                          t.pageCount, t.rowCount, static_cast<uint32_t>(n));
        at += 40;
        for (size_t j = 0; j < n; ++j) p[at++] = static_cast<uint8_t>(t.name[j]);
        for (uint32_t j = 0; j < t.columnCount; ++j) {
            const WritableColumn& col = t.columns[j]; (void)writableName(col.name, n);
            encodeColumnPrefix(p + at, j, col.type, col.nullable, static_cast<uint32_t>(n));
            at += 16;
            for (size_t k = 0; k < n; ++k) p[at++] = static_cast<uint8_t>(col.name[k]);
        }
    }
    return DbResult::ok();
}

DbResult decodeWritableCatalog(const uint8_t* p, size_t size, uint64_t pages,
                               WritableCatalog& output) {
    if (!p || size < kCatalogPayloadSize || loadLe32(p) != kCatalogMagic)
        return DbResult::error(DbStatus::CorruptPage, "invalid catalog signature");
    const uint16_t version = loadLe16(p + 4);
    WritableCatalog c = {}; c.nextId = 1;
    if (version == kCatalogVersionLegacy) { output = c; return DbResult::ok(); }
    if (version != kCatalogVersion)
        return DbResult::error(DbStatus::UnsupportedOperation, "catalog indexes or defaults are outside this profile");
    if (size < kCatalogRootHeaderSize)
        return DbResult::error(DbStatus::CorruptPage, "truncated catalog root");
    c.count = loadLe32(p + 8); c.nextId = loadLe32(p + 12);
    if (loadLe32(p + 16) || loadLe32(p + 20))
        return DbResult::error(DbStatus::UnsupportedOperation, "catalog continuations are outside this profile");
    if (c.count > kWritableTables || !c.nextId || loadLe32(p + 24) != c.count)
        return DbResult::error(DbStatus::CorruptPage, "invalid catalog counts");
    size_t at = kCatalogRootHeaderSize;
    for (uint32_t i = 0; i < c.count; ++i) {
        if (at > size || size - at < 40) return DbResult::error(DbStatus::CorruptPage, "truncated table");
        WritableTable& t = c.tables[i];
        t.id = loadLe32(p + at); t.schemaVersion = loadLe32(p + at + 4);
        t.columnCount = loadLe32(p + at + 8); t.firstPage = loadLe64(p + at + 12);
        t.pageCount = loadLe32(p + at + 20); t.rowCount = loadLe64(p + at + 24);
        const uint32_t flags = loadLe32(p + at + 32), n = loadLe32(p + at + 36);
        at += 40;
        if (!t.id || t.id >= c.nextId || !t.schemaVersion || !t.columnCount ||
            t.columnCount > kWritableColumns || flags || n > size - at ||
            !validNameBytes(p + at, n) || (t.pageCount == 0) != (t.firstPage == 0) ||
            (t.firstPage && t.firstPage >= pages) || t.pageCount >= pages)
            return DbResult::error(DbStatus::CorruptPage, "invalid table metadata");
        copyName(t.name, p + at, n); at += n;
        for (uint32_t j = 0; j < i; ++j)
            if (c.tables[j].id == t.id || writableNamesEqual(c.tables[j].name, t.name))
                return DbResult::error(DbStatus::CorruptPage, "duplicate table");
        for (uint32_t j = 0; j < t.columnCount; ++j) {
            if (at > size || size - at < 16) return DbResult::error(DbStatus::CorruptPage, "truncated column");
            WritableColumn& col = t.columns[j];
            const uint32_t ordinal = loadLe32(p + at), f = loadLe32(p + at + 8);
            col.type = loadLe16(p + at + 4);
            const uint16_t nullable = loadLe16(p + at + 6);
            const uint32_t len = loadLe32(p + at + 12); at += 16;
            if (ordinal != j || f || nullable > 1 || col.type < 1 || col.type > 6 ||
                len > size - at || !validNameBytes(p + at, len))
                return DbResult::error(DbStatus::CorruptPage, "invalid column metadata");
            col.nullable = nullable != 0; copyName(col.name, p + at, len); at += len;
            for (uint32_t k = 0; k < j; ++k)
                if (writableNamesEqual(t.columns[k].name, col.name))
                    return DbResult::error(DbStatus::CorruptPage, "duplicate column");
        }
    }
    output = c;
    return DbResult::ok();
}
}} // namespace gxos::db
