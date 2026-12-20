#pragma once

#include "database_header.h"
#include "database_record_codec.h"
#include "database_commit_order.h"
#include "portable/gx_native_file_port.h"
#include "portable/gx_array.h"
#include "portable/gx_wal_scan.h"

namespace gxos { namespace db {

// Bounded SQL2 catalog profile. Names are UTF-8 and NUL terminated.
enum { kWritableTables = 8, kWritableColumns = 8, kWritableNameBytes = 64,
       kWritableTransactionPages = 64, kWritablePathBytes = 256 };
enum class WritableType : uint16_t {
    Boolean = 1, Int32 = 2, Int64 = 3, Float64 = 4, Text = 5, Blob = 6
};

struct WritableColumn {
    char name[kWritableNameBytes + 1];
    uint16_t type; // SQL2 DbType numeric value
    bool nullable;
};
struct WritableTable {
    char name[kWritableNameBytes + 1];
    uint32_t id, schemaVersion, columnCount;
    uint64_t firstPage, rowCount;
    uint32_t pageCount;
    WritableColumn columns[kWritableColumns];
};
struct WritableCatalog {
    uint32_t count, nextId;
    WritableTable tables[kWritableTables];
};

// Single session, serialized admission. The caller owns the object and the
// allocator/provider contexts. Concurrent calls return Busy. A transaction is
// owned by the caller until commit/rollback; do not hand it to another caller.
// Row byte fields returned by readRow borrow session scratch until the next
// call. Explicit close reports provider errors. Destruction only releases.
class WritableDatabase {
public:
    WritableDatabase(const NativeDatabaseFileApi& api, const GxAllocator& allocator);
    ~WritableDatabase();
    WritableDatabase(const WritableDatabase&) = delete;
    WritableDatabase& operator=(const WritableDatabase&) = delete;

    DbResult create(const char* path, uint32_t pageSize, const uint8_t id[16],
                    uint64_t creationTime);
    DbResult open(const char* path);
    DbResult close();
    DbResult begin();
    DbResult createTable(const char* name, const WritableColumn* columns,
                         size_t count, uint32_t& id);
    DbResult insert(const char* table, const SqlRowField* fields, size_t count);
    DbResult commit();
    DbResult rollback();
    DbResult describe(const char* table, WritableTable& out);
    DbResult readRow(const char* table, uint64_t ordinal, SqlRowField* fields,
                     size_t capacity, size_t& count);
    DbResult unsupported() const;

private:
    class Writer;
    struct Recovery;
    static int32_t nativeCode(NativeFileStatus s) { return static_cast<int32_t>(s); }
    static bool readWal(void* context, uint64_t offset, uint8_t* data, size_t size);
    static GxWalScanStatus visitWal(void* context, uint8_t type, uint64_t id,
                                    const uint8_t* data, uint32_t size);
    DbResult start(const char* path, bool create, uint32_t pageSize,
                   const uint8_t* id, uint64_t time);
    DbResult initializeScratch();
    DbResult openWal(bool create);
    DbResult recover();
    DbResult checkpoint();
    DbResult readPage(uint64_t id);
    DbResult stage(uint64_t id, PageType type, const uint8_t* payload, size_t size);
    DbResult saveCatalog();
    DbResult loadCatalog();
    DbResult appendRecord(uint8_t type, uint64_t id, const uint8_t* data, uint32_t size);
    DbResult appendBytes(const uint8_t* data, size_t size);
    DbResult release();
    DbResult requireTransaction() const;
    WritableTable* findTable(const char* name);
    NativeDatabaseFileApi _api;
    GxAllocator _allocator;
    NativeFilePort _db, _wal;
    DatabaseHeader _header;
    WritableCatalog _catalog, _working;
    GxTransactionPageOverlay _pages;
    GxArray _scratch, _payload, _row, _record;
    uint64_t _walOffset, _generation, _lastTx, _nextPage;
    bool _open, _active, _catalogDirty, _failed, _recoveryRequired, _needsCheckpoint, _busy;
    char _walPath[kWritablePathBytes];
};

}} // namespace gxos::db
