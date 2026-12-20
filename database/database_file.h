#pragma once
// guideXOS SQL -- Phase SQL1
// DatabaseFile: owns an opened .gxdb file and implements page-oriented I/O,
// append-only allocation, validation and the SQL1 durability contract.
//
// Durability contract (SQL1):
//   * writePage/allocatePage issue the underlying positional write immediately.
//   * flush() writes the header page last (so the header never references an
//     unwritten page) and then requests an OS durability barrier.
//   * close() flushes best-effort before closing.
//   * There is NO write-ahead log and NO atomic multi-page transaction. A
//     crash can leave uncommitted orphan pages past the header's page count;
//     those are ignored on reopen and overwritten by the next allocation.
//     Full WAL / crash-atomic transactions are deferred to a later phase.

#include <stdint.h>
#include <memory>
#include <string>
#include <vector>

#include "database_diagnostics.h"
#include "database_format.h"
#include "database_header.h"
#include "database_io.h"
#include "database_page.h"
#include "database_pagestore.h"
#include "database_result.h"
#include "portable/gx_allocator.h"
#include "portable/gx_owned_page.h"

namespace gxos {
namespace db {

struct DatabaseCreateOptions {
    uint32_t pageSize;
    bool overwriteExisting;
    bool generateDatabaseId;
    uint8_t databaseId[16];
    uint64_t creationTimeUnixNanos; // 0 => use current time
    uint32_t bufferCapacity;        // 0 => default buffer size
    // Optional allocator for committed page-cache descriptors and images.
    // The allocator is copied; its context must outlive the Database.
    const GxAllocator* pageCacheAllocator;
    // Optional allocator for bounded transaction-owned serialized page images.
    // The allocator is copied; its context must outlive the Database.
    const GxAllocator* transactionPageAllocator;

    DatabaseCreateOptions()
        : pageSize(kDefaultPageSize),
          overwriteExisting(false),
          generateDatabaseId(true),
          creationTimeUnixNanos(0),
          bufferCapacity(0),
          pageCacheAllocator(nullptr), transactionPageAllocator(nullptr) {
        for (int i = 0; i < 16; ++i) {
            databaseId[i] = 0;
        }
    }
};

struct DatabaseOpenOptions {
    bool readOnly;
    bool validateAllPages;
    // Relational SQL3 open defers page-length and page-content validation until
    // after its WAL has been scanned. Low-level database opens keep this false.
    bool deferPageValidationForWalRecovery;
    uint32_t bufferCapacity; // 0 => default buffer size
    // Optional allocator for committed page-cache descriptors and images.
    // The allocator is copied; its context must outlive the open Database.
    const GxAllocator* pageCacheAllocator;
    // Optional explicit allocator for WAL scan scratch, retained page images,
    // and recovery coverage scratch. The allocator is copied; its context must
    // outlive the open Database.
    const GxAllocator* walRecordAllocator;
    // Optional allocator for bounded transaction-owned serialized page images.
    // The allocator is copied; its context must outlive the Database.
    const GxAllocator* transactionPageAllocator;

    DatabaseOpenOptions()
        : readOnly(false), validateAllPages(false),
          deferPageValidationForWalRecovery(false), bufferCapacity(0),
          pageCacheAllocator(nullptr), walRecordAllocator(nullptr),
          transactionPageAllocator(nullptr) {}
};

class DatabaseFile : public PageAccess {
public:
    DatabaseFile();
    ~DatabaseFile();

    DatabaseFile(DatabaseFile&&) noexcept;
    DatabaseFile& operator=(DatabaseFile&&) noexcept;
    DatabaseFile(const DatabaseFile&) = delete;
    DatabaseFile& operator=(const DatabaseFile&) = delete;

    // Creates a new database on `file` (ownership transferred). `file` must
    // already be open and writable/empty.
    static DbResult create(std::unique_ptr<IDatabaseFile> file,
                           const DatabaseCreateOptions& options,
                           std::unique_ptr<DatabaseFile>& out);

    // Opens and validates an existing database on `file`.
    static DbResult open(std::unique_ptr<IDatabaseFile> file,
                         const DatabaseOpenOptions& options,
                         std::unique_ptr<DatabaseFile>& out);

    // Flushes any pending header update and closes the file. Returns the flush
    // result when a write-back was attempted.
    DbResult close();
    // Release the handle without writing a dirty header after an uncertain
    // publication. The retained WAL must be recovered before further use.
    DbResult abandonForRecovery();
    bool isOpen() const { return _open; }
    bool isReadOnly() const override { return _readOnly; }

    // Reads a full page. Page 0 (the header page) is not readable here.
    DbResult readPage(uint64_t pageId, DatabasePage& out) override;

    // Reads one exact encoded page directly into a caller-configured portable
    // owner. The owner retains its allocator callbacks and borrowed context;
    // that context must outlive the owner, including after this file closes.
    DbResult readOwnedPage(uint64_t pageId, GxOwnedPage& out);

    // Reads and validates one full serialized page into caller-owned storage.
    // This is used by the portable committed-page cache to avoid a temporary
    // hosted vector and to keep failed reads out of resident entries.
    DbResult readPageImage(uint64_t pageId, uint8_t* image,
                           uint32_t imageSize);

    // Overwrites an already-allocated page (1 <= pageId < pageCount).
    DbResult writePage(const DatabasePage& page) override;

    // SQL3 recovery redo for a validated, allocator-owned serialized page
    // image. Writes exact bytes without a temporary hosted page/vector.
    DbResult writePageImage(uint64_t pageId, const uint8_t* image,
                            uint32_t imageSize);

    // Appends a new page. Returns its id in `outPageId`.
    DbResult allocatePage(PageType type, uint64_t& outPageId) override;

    // Durability barrier: writes a dirty header, then flushes the file.
    DbResult flush();

    // Validates the physical page extent and page contents after any WAL redo.
    DbResult validateOpenedPages(bool validateAllPages);
    DbResult getFileSize(uint64_t& outSize);

    // SQL3: updates the in-memory allocated page count and marks the header
    // dirty. Used by commit/recovery to publish transaction allocations before
    // committed page images are installed. Does not write to the file.
    DbResult setPageCount(uint64_t pageCount);

    // SQL3 recovery: adopts the durable page count / root page id recorded in a
    // committed WAL header image, preserving the database identity. Does not
    // write to the file until the next flush().
    DbResult applyHeaderImage(const DatabaseHeader& image);

    const DatabaseHeader& header() const { return _header; }
    uint32_t pageSize() const override { return _header.pageSize; }
    uint64_t pageCount() const override { return _header.pageCount; }
    uint64_t rootPageId() const { return _header.rootPageId; }
    const DatabaseDiagnostics& diagnostics() const { return _diagnostics; }
    DbResult lastError() const { return _lastError; }

private:
    DbResult fail(DbStatus status, const std::string& message);
    DbResult writeHeaderPage();
    DbResult validateBootstrap(const GxOwnedPage& root);
    bool computePageOffset(uint64_t pageId, uint64_t& outOffset) const;
    DbResult refreshDiagnostics();

    std::unique_ptr<IDatabaseFile> _file;
    DatabaseHeader _header;
    DatabaseDiagnostics _diagnostics;
    DbResult _lastError;
    bool _open;
    bool _readOnly;
    bool _headerDirty;
};

} // namespace db
} // namespace gxos
