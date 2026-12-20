#pragma once
// guideXOS SQL -- Phase SQL2/SQL3
// Database: the relational facade over DatabaseFile + BufferManager + Catalog,
// now with crash-atomic transactions backed by a sidecar write-ahead log.
//
//   DatabaseEngine
//       |
//   Database  (also a PageAccess: the committed view)
//       |
//       +-- DatabaseFile      (page I/O, validation, durability)
//       +-- BufferManager     (bounded committed page cache)
//       +-- Catalog           (durable table/column metadata)
//       +-- HeapTable         (row storage, insert, scan)
//       +-- WriteAheadLog     (sidecar redo log, SQL3)
//       +-- Transaction       (single-writer private overlay, SQL3)
//
// The relational API is the execution target for the future SQL layer. It
// deliberately contains no parser, planner or SQL token concepts.

#include <stdint.h>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "database_buffer.h"
#include "database_catalog.h"
#include "database_diagnostics.h"
#include "database_file.h"
#include "database_pagestore.h"
#include "database_result.h"
#include "database_schema.h"
#include "database_wal.h"

namespace gxos {
namespace db {

class Database;
class Table;
class Transaction;
class DatabaseReadView;
class DatabaseCoordinatorTestAccess;
struct IndexRangeBound;
struct IndexValidation;

// Holds the database-instance publication coordinator for a bounded hosted
// read operation. The captured page metadata and page view remain valid until
// this object is released. This is an operation view, not a transaction-start
// snapshot. The Database must outlive the view, and the view must be released
// on its acquiring thread.
class DatabaseReadView {
public:
    DatabaseReadView();
    ~DatabaseReadView();
    DatabaseReadView(const DatabaseReadView&) = delete;
    DatabaseReadView& operator=(const DatabaseReadView&) = delete;
    DatabaseReadView(DatabaseReadView&&) = delete;
    DatabaseReadView& operator=(DatabaseReadView&&) = delete;

    bool isActive() const { return _database != nullptr; }
    uint32_t pageSize() const { return _pageSize; }
    uint64_t pageCount() const { return _pageCount; }
    DbResult readPage(uint64_t pageId, DatabasePage& out);
    DbResult indexRoot(uint32_t indexId, uint64_t& outRootPageId,
                       DbType& outKeyType) const;
    void release();

private:
    friend class Database;
    Database* _database;
    PageAccess* _pages;
    Transaction* _transaction;
    const GxAllocator* _scratchAllocator;
    uint32_t _pageSize;
    uint64_t _pageCount;
    std::unique_lock<std::recursive_mutex> _guard;
};

class Database : public PageAccess {
public:
    // Creates a new database with an empty relational catalog.
    static DbResult create(const std::string& path,
                            const DatabaseCreateOptions& options,
                            std::unique_ptr<Database>& out,
                            IDatabaseFileSystem* fileSystem = nullptr);

    // Opens an existing database (SQL1 or SQL2) and loads its catalog. When a
    // committed WAL is present a writable open replays it; a read-only open
    // returns RecoveryRequired instead of mutating the database.
    static DbResult open(const std::string& path,
                          const DatabaseOpenOptions& options,
                          std::unique_ptr<Database>& out,
                          IDatabaseFileSystem* fileSystem = nullptr);

    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    // Flushes dirty committed buffer pages and the catalog, then checkpoints
    // the WAL. Fails with TransactionAlreadyActive while a transaction is open.
    DbResult close();
    DbResult flush();

    bool isOpen() const { return _open; }
    bool isReadOnly() const override { return _readOnly; }

    // ---- PageAccess (committed view) ------------------------------------
    uint32_t pageSize() const override;
    uint64_t pageCount() const override;
    DbResult readPage(uint64_t pageId, DatabasePage& out) override;
    // Reads the committed page into an independently caller-owned portable
    // image. Initialize `out` with a valid allocator and this database's page
    // size first. The allocator context must outlive `out`; it is not borrowed
    // from the database, cache, or active transaction.
    DbResult readOwnedPage(uint64_t pageId, GxOwnedPage& out);
    DbResult writePage(const DatabasePage& page) override;
    DbResult allocatePage(PageType type, uint64_t& outPageId) override;

    // ---- Explicit transactions ------------------------------------------
    // Begins the single active writer transaction. Fails with
    // TransactionAlreadyActive if one is already open. The caller owns the
    // returned transaction and must commit() or rollback() it.
    DbResult beginTransaction(std::unique_ptr<Transaction>& out);
    Transaction* activeTransaction() { return _activeTx; }
    const Transaction* activeTransaction() const { return _activeTx; }
    void finishTransaction(Transaction* tx, bool committed);

    // Acquires a hosted, database-instance read view. Keep it alive across the
    // complete point lookup or range scan. All facade publication operations
    // on this Database instance use the same coordinator. The guard must be
    // released on the thread that acquired it. Raw catalog/cache/file access,
    // other Database handles, other processes, and external file writers are
    // outside this coordination contract.
    DbResult acquireReadView(DatabaseReadView& out);

    // The page view the relational layer must use: the active transaction when
    // one exists, otherwise the committed view.
    PageAccess& pages();

    // Temporary operation storage follows the active page view: transaction
    // scratch while a writer is active, or the database cache allocator for
    // committed read operations. The pointer is borrowed for the call scope.
    const GxAllocator* scratchAllocator() const;

    // ---- Relational API --------------------------------------------------
    DbResult createTable(const TableDefinition& def, uint32_t& outTableId);
    DbResult listTables(std::vector<TableInfo>& out) const;
    DbResult describeTable(const std::string& name, TableDefinition& out) const;
    DbResult openTable(const std::string& name, std::unique_ptr<Table>& out);

    // ---- SQL6 indexes ----------------------------------------------------
    // Creates an index and builds it over the existing rows. When no explicit
    // transaction is active the whole operation is wrapped in one implicit
    // transaction, so a failure leaves no catalog entry and no index pages.
    DbResult createIndex(const IndexDefinition& def, uint32_t& outIndexId);

    // SQL8: drops a user-created ordinary index. Rejects system-owned and
    // constraint-backed indexes.
    DbResult dropIndex(const std::string& name);

    DbResult listIndexes(std::vector<IndexInfo>& out) const;
    DbResult describeIndex(const std::string& name, IndexInfo& out) const;

    // ---- SQL8 schema lifecycle --------------------------------------------
    // Drops a table and all its owned metadata (columns, indexes, FKs).
    DbResult dropTable(const std::string& name);

    // Appends a column to an existing table. The new column is backfilled
    // with its DEFAULT (or NULL) for all existing rows.
    DbResult alterTableAddColumn(const std::string& name, const ColumnDefinition& col);

    // SQL8: lists foreign keys.
    DbResult listForeignKeys(std::vector<ForeignKeyInfo>& out) const;

    // SQL8: relational integrity validator. Verifies every foreign-key record,
    // its referenced PK/UNIQUE index and its system-owned support index, and
    // that every non-NULL child key resolves to a parent row. Does not repair
    // anything; `message` receives a bounded reason on failure.
    DbResult validateIntegrity(std::string& message);

    // The first index on (tableId, columnOrdinal), or nullptr. Used by the
    // access-path selector.
    const Catalog::IndexRecord* findIndexForColumn(uint32_t tableId,
                                                   uint32_t columnOrdinal) const;

    // Index access paths. `logicalKey` is an encoded key from encodeIndexKey.
    // Lookup returns every row locator with that exact logical key; range
    // returns locators satisfying the bound. Corrupt pages return CorruptPage
    // (never a silent fallback).
    DbResult indexLookup(uint32_t indexId, const std::vector<uint8_t>& logicalKey,
                         std::vector<RowLocator>& out);
    DbResult indexRange(uint32_t indexId, const IndexRangeBound& bound,
                        std::vector<RowLocator>& out);

    // Structural validation of one index (test/diagnostic).
    DbResult validateIndex(uint32_t indexId, IndexValidation& out);

    // Internal: scans the owning table and builds all entries for an index
    // record that was just added to the catalog. Called by Transaction so the
    // catalog entry and the index pages are in the same transaction.
    DbResult buildIndex(uint32_t indexId);

    const DatabaseDiagnostics& diagnostics() const { return _diagnostics; }

    // Accessors for the relational layer and tests.
    DatabaseFile& file() { return *_file; }
    BufferManager& buffer() { return *_buffer; }
    Catalog& catalog() { return _catalog; }
    WriteAheadLog& wal() { return *_wal; }
    uint32_t bufferCapacity() const;

    // Monotonic epoch bumped on rollback so cached heap-chain positions are
    // re-resolved. Committed transactions do not invalidate caches.
    uint64_t dataEpoch() const { return _dataEpoch; }

    // Volatile, database-wide schema epoch for runtime prepared-plan
    // invalidation. It is never persisted and advances for successful DDL,
    // including transaction-local DDL (rollback does not revive old plans).
    uint64_t schemaGeneration() const { return _schemaGeneration; }

    // Marks the catalog as needing a durable re-save on commit.
    void markCatalogDirty();

    // Updates only the buffer-related diagnostics fields (cheap; safe to call
    // after every relational operation).
    void refreshBufferDiagnostics();

private:
    friend class Transaction;
    friend class Table;
    friend class DatabaseReadView;
    friend class DatabaseCoordinatorTestAccess;

    Database();
    DbResult openImpl(const std::string& path, const DatabaseOpenOptions& options,
                      const DatabaseCreateOptions& createOptions, bool create,
                      IDatabaseFileSystem* fileSystem);
    DbResult openAndRecoverWal(IDatabaseFileSystem& fileSystem,
                               bool validateAllPages);
    DbResult ensureWalOpen();
    DbResult installCommittedPageImage(uint64_t pageId, const uint8_t* image,
                                       size_t imageSize);
    DbResult applyRecovery(const std::vector<WalTransaction>& transactions);
    DbResult validateRecoveryCoverage(const std::vector<WalTransaction>& transactions);
    DbResult ensureWriteAllowed() const;
    void refreshDiagnostics();

    // Recursive because public relational operations compose transaction,
    // table, and index helpers synchronously on the same calling thread.
    // The portable B+ tree layer does not depend on this hosted coordinator.
    mutable std::recursive_mutex _operationMutex;
    uint32_t _activeReadViews;
    std::unique_ptr<DatabaseFile> _file;
    std::unique_ptr<BufferManager> _buffer;
    std::unique_ptr<WriteAheadLog> _wal;
    Catalog _catalog;
    DatabaseDiagnostics _diagnostics;
    bool _open;
    bool _readOnly;
    bool _catalogDirty;
    bool _walNeedsRollback;
    bool _walCommitUncertain;
    GxAllocator _walRecordAllocator;
    bool _hasWalRecordAllocator;
    GxAllocator _transactionPageAllocator;
    bool _hasTransactionPageAllocator;
    Transaction* _activeTx;
    uint64_t _nextTxId;
    bool _transactionIdsExhausted;
    uint64_t _dataEpoch;
    uint64_t _schemaGeneration;
    std::string _walPath;
    IDatabaseFileSystem* _fileSystem;
};

} // namespace db
} // namespace gxos
