#include "database_transaction.h"
#include "database_commit_order.h"

#include "database_heap.h"
#include "database_relational.h"
#include "database_wal.h"
#include "portable/gx_allocator_hosted.h"

#include <new>
#include <utility>

namespace gxos {
namespace db {

namespace {

class HostedCommitWriter : public CommitWalWriter {
public:
    explicit HostedCommitWriter(WriteAheadLog& wal)
        : began(false), commitAttempted(false), _wal(wal) {}
    DbResult begin(uint64_t id) override {
        DbResult r = _wal.appendBegin(id); began = r.isOk(); return r;
    }
    DbResult page(uint64_t id, uint64_t pageId, const uint8_t* image,
                  size_t size) override { return _wal.appendPageImageImage(id, pageId, image, size); }
    DbResult header(uint64_t id, const DatabaseHeader& image) override {
        return _wal.appendHeaderImage(id, image);
    }
    DbResult commit(uint64_t id) override { commitAttempted = true; return _wal.appendCommit(id); }
    DbResult sync() override { return _wal.sync(); }
    bool began, commitAttempted;
private:
    WriteAheadLog& _wal;
};

void incrementSaturated(uint64_t* value) {
    if (*value != UINT64_MAX) ++*value;
}

DbResult transactionPageStatus(GxStatus status, const char* operation) {
    if (status == GxStatus::OutOfMemory ||
        status == GxStatus::UnsupportedAlignment) {
        return DbResult::error(DbStatus::NoSpace, operation);
    }
    if (status == GxStatus::ResourceLimit || status == GxStatus::Overflow) {
        return DbResult::error(DbStatus::TransactionTooLarge, operation);
    }
    if (status == GxStatus::CorruptData) {
        return DbResult::error(DbStatus::CorruptPage, operation);
    }
    return DbResult::error(DbStatus::InvalidArgument, operation);
}

} // namespace

Transaction::Transaction(Database& db, uint64_t id, uint64_t basePageCount,
                         const GxAllocator* pageAllocator)
    : _db(db), _id(id), _basePageCount(basePageCount), _nextPageId(basePageCount),
      _pageAllocator(pageAllocator ? *pageAllocator : GxAllocator()),
      _pageOverlay(), _catalogSnapshot(db.catalog()),
      _catalogChanged(false), _active(true) {}

Transaction::~Transaction() {
    gxTransactionPageOverlayDestroy(&_pageOverlay);
}

DbResult Transaction::init() {
    if (!_pageAllocator.allocate || !_pageAllocator.deallocate) {
        size_t maximumAllocation = static_cast<size_t>(kMaxTransactionPages) *
                                   sizeof(GxTransactionPageEntry);
        size_t indexCapacity = 0;
        size_t indexBytes = 0;
        const GxStatus indexSizeStatus = gxTransactionPageIndexStorageSize(
            kMaxTransactionPages, &indexCapacity, &indexBytes);
        if (indexSizeStatus != GxStatus::Ok) {
            return transactionPageStatus(indexSizeStatus,
                                         "transaction page index size overflow");
        }
        if (maximumAllocation < indexBytes) maximumAllocation = indexBytes;
        if (maximumAllocation < pageSize()) maximumAllocation = pageSize();
        const GxStatus hostedStatus = gxHostedAllocatorInit(
            &_pageAllocator, maximumAllocation);
        if (hostedStatus != GxStatus::Ok) {
            return transactionPageStatus(hostedStatus,
                                         "transaction page allocator initialization failed");
        }
    }
    const GxStatus status = gxTransactionPageOverlayInit(
        &_pageOverlay, &_pageAllocator, pageSize(), kMaxTransactionPages);
    if (status != GxStatus::Ok) {
        return transactionPageStatus(status,
                                     "transaction page overlay allocation failed");
    }
    return DbResult::ok();
}

uint32_t Transaction::pageSize() const { return _db.pageSize(); }

uint64_t Transaction::pageCount() const { return _nextPageId; }

DbResult Transaction::readPage(uint64_t pageId, DatabasePage& out) {
    std::lock_guard<std::recursive_mutex> operationGuard(_db._operationMutex);
    if (!_active) {
        return DbResult::error(DbStatus::NoActiveTransaction, "transaction is not active");
    }
    if (pageId == kHeaderPageId) {
        return DbResult::error(DbStatus::InvalidArgument, "page 0 is the header page");
    }
    bool found = false;
    size_t ownerIndex = 0;
    const GxStatus lookupStatus = gxTransactionPageOverlayFind(
        &_pageOverlay, pageId, &found, &ownerIndex);
    if (lookupStatus == GxStatus::CorruptData) {
        return DbResult::error(DbStatus::Internal,
                               "transaction page-owner index is inconsistent");
    }
    if (lookupStatus != GxStatus::Ok) {
        return transactionPageStatus(lookupStatus,
                                     "transaction page lookup failed");
    }
    if (found) {
        const GxTransactionPageEntry* entry = gxTransactionPageOverlayAt(
            &_pageOverlay, ownerIndex);
        if (!entry || entry->pageId != pageId || !entry->image) {
            return DbResult::error(DbStatus::Internal,
                                   "transaction page-owner index is inconsistent");
        }
        try {
            return DatabasePage::parse(entry->image, pageSize(), pageSize(),
                                       pageId, out);
        } catch (const std::bad_alloc&) {
            return DbResult::error(DbStatus::NoSpace,
                                   "transaction page read allocation failed");
        }
    }
    if (pageId < _basePageCount) {
        return _db.readPage(pageId, out);
    }
    return DbResult::error(DbStatus::OutOfBounds, "page id outside transaction view");
}

DbResult Transaction::writePage(const DatabasePage& page) {
    return writePagePayload(page.pageId, page.type, page.flags, page.generation,
                            page.payload.empty() ? nullptr : page.payload.data(),
                            page.payload.size());
}

DbResult Transaction::stagePagePayload(uint64_t pageId, PageType type,
                                       uint16_t flags, uint32_t generation,
                                       const uint8_t* payload,
                                       size_t payloadSize) {
    std::lock_guard<std::recursive_mutex> operationGuard(_db._operationMutex);
    DbResult allowed = _db.ensureWriteAllowed();
    if (!allowed.isOk()) return allowed;
    if (!_active) {
        return DbResult::error(DbStatus::NoActiveTransaction, "transaction is not active");
    }
    if (pageId == kHeaderPageId) {
        return DbResult::error(DbStatus::InvalidArgument, "page 0 is the header page");
    }
    bool replaced = false;
    const GxStatus status = gxTransactionPageOverlayStage(
        &_pageOverlay, pageId, static_cast<uint16_t>(type), flags, generation,
        payload, payloadSize, &replaced);
    if (status == GxStatus::CorruptData) {
        return DbResult::error(DbStatus::Internal,
                               "transaction page-owner index is inconsistent");
    }
    if (status != GxStatus::Ok) {
        return transactionPageStatus(status,
                                     "transaction page staging failed");
    }
    (void)replaced;
    return DbResult::ok();
}

DbResult Transaction::writePagePayload(uint64_t pageId, PageType type,
                                       uint16_t flags, uint32_t generation,
                                       const uint8_t* payload,
                                       size_t payloadSize) {
    std::lock_guard<std::recursive_mutex> operationGuard(_db._operationMutex);
    return stagePagePayload(pageId, type, flags, generation, payload,
                            payloadSize);
}

DbResult Transaction::allocatePagePayload(PageType type, uint16_t flags,
                                          uint32_t generation,
                                          const uint8_t* payload,
                                          size_t payloadSize,
                                          uint64_t& outPageId) {
    std::lock_guard<std::recursive_mutex> operationGuard(_db._operationMutex);
    DbResult allowed = _db.ensureWriteAllowed();
    if (!allowed.isOk()) return allowed;
    if (!_active) {
        return DbResult::error(DbStatus::NoActiveTransaction,
                               "transaction is not active");
    }
    if (_nextPageId >= kMaxPageCount) {
        return DbResult::error(DbStatus::NoSpace,
                               "database reached the page count limit");
    }
    if (gxTransactionPageOverlayCount(&_pageOverlay) >=
        kMaxTransactionPages) {
        return DbResult::error(DbStatus::TransactionTooLarge,
                               "transaction modified page limit exceeded");
    }
    const uint64_t pageId = _nextPageId;
    DbResult result = stagePagePayload(pageId, type, flags, generation,
                                       payload, payloadSize);
    if (!result.isOk()) return result;
    ++_nextPageId;
    outPageId = pageId;
    return DbResult::ok();
}

DbResult Transaction::allocatePage(PageType type, uint64_t& outPageId) {
    std::lock_guard<std::recursive_mutex> operationGuard(_db._operationMutex);
    DbResult allowed = _db.ensureWriteAllowed();
    if (!allowed.isOk()) return allowed;
    if (!_active) {
        return DbResult::error(DbStatus::NoActiveTransaction, "transaction is not active");
    }
    if (_nextPageId >= kMaxPageCount) {
        return DbResult::error(DbStatus::NoSpace, "database reached the page count limit");
    }
    if (gxTransactionPageOverlayCount(&_pageOverlay) >= kMaxTransactionPages) {
        return DbResult::error(DbStatus::TransactionTooLarge,
                               "transaction modified page limit exceeded");
    }
    const uint64_t id = _nextPageId;
    DatabasePage page;
    page.pageId = id;
    page.type = type;
    page.flags = 0;
    page.payloadSize = 0;
    page.generation = 0;
    DbResult result = writePage(page);
    if (!result.isOk()) return result;
    ++_nextPageId;
    outPageId = id;
    return DbResult::ok();
}

DbResult Transaction::createTable(const TableDefinition& def, uint32_t& outTableId) {
    std::lock_guard<std::recursive_mutex> operationGuard(_db._operationMutex);
    DbResult allowed = _db.ensureWriteAllowed();
    if (!allowed.isOk()) return allowed;
    if (!_active) {
        return DbResult::error(DbStatus::NoActiveTransaction, "transaction is not active");
    }
    DbResult result = _db.catalog().addTable(def, pageSize(), outTableId);
    if (!result.isOk()) {
        return result;
    }
    ++_db._schemaGeneration;
    markCatalogChanged();
    return DbResult::ok();
}

DbResult Transaction::createIndex(const IndexDefinition& def, uint32_t& outIndexId) {
    std::lock_guard<std::recursive_mutex> operationGuard(_db._operationMutex);
    DbResult allowed = _db.ensureWriteAllowed();
    if (!allowed.isOk()) return allowed;
    if (!_active) {
        return DbResult::error(DbStatus::NoActiveTransaction, "transaction is not active");
    }
    DbResult result = _db.catalog().addIndex(def, pageSize(), outIndexId);
    if (!result.isOk()) {
        return result;
    }
    ++_db._schemaGeneration;
    markCatalogChanged();
    result = _db.buildIndex(outIndexId);
    return result;
}

DbResult Transaction::openTable(const std::string& name, std::unique_ptr<Table>& out) {
    if (!_active) {
        return DbResult::error(DbStatus::NoActiveTransaction, "transaction is not active");
    }
    const Catalog::TableRecord* rec = _db.catalog().findTable(name);
    if (rec == nullptr) {
        return DbResult::error(DbStatus::InvalidArgument, "no such table");
    }
    out.reset(new Table(_db, rec->tableId));
    return DbResult::ok();
}

DbResult Transaction::commit() {
    std::lock_guard<std::recursive_mutex> operationGuard(_db._operationMutex);
    DbResult allowed = _db.ensureWriteAllowed();
    if (!allowed.isOk()) return allowed;
    if (!_active) {
        return DbResult::error(DbStatus::NoActiveTransaction, "transaction is not active");
    }

    // 1. Serialize the catalog into the transaction overlay if it changed.
    if (_catalogChanged) {
        DbResult result = _db.catalog().save(*this, _db.file().rootPageId(), pageSize());
        if (!result.isOk()) {
            rollback();
            return DbResult::error(DbStatus::CommitFailed, result.message());
        }
    }

    HostedCommitWriter wal(_db.wal());
    DatabaseHeader image = _db.file().header();
    image.pageCount = _nextPageId;
    DbResult result = writeCommitWal(wal, _id, _pageOverlay,
                                     headerChanged() ? &image : nullptr, pageSize());
    if (!result.isOk()) {
        rollback();
        // Before COMMIT, no pages were published. A partial transaction can
        // be removed by flushing prior commits and checkpointing. Once
        // COMMIT is attempted, its durable outcome may be uncertain.
        if (wal.commitAttempted) {
            _db._diagnostics.recoveryRequired = true;
            _db._walCommitUncertain = true;
        }
        else if (wal.began || result.status() == DbStatus::IoError)
            _db._walNeedsRollback = true;
        return DbResult::error(DbStatus::CommitFailed, result.message());
    }

    // 7. Publish committed page images into the committed view.
    result = _db.file().setPageCount(_nextPageId);
    if (!result.isOk()) {
        _db._diagnostics.recoveryRequired = true;
        _db.finishTransaction(this, true);
        _active = false;
        return DbResult::error(DbStatus::CommitFailed, result.message());
    }
    for (size_t i = 0; i < gxTransactionPageOverlayCount(&_pageOverlay); ++i) {
        const GxTransactionPageEntry* entry =
            gxTransactionPageOverlayAt(&_pageOverlay, i);
        if (!entry || !entry->image) {
            result = DbResult::error(DbStatus::Internal,
                                     "transaction page owner is incomplete");
        } else {
            result = _db.installCommittedPageImage(
                entry->pageId, entry->image, pageSize());
        }
        if (!result.isOk()) {
            // WAL COMMIT is already durable. Keep reads from the committed
            // view blocked until reopening replays the retained WAL.
            _db._diagnostics.recoveryRequired = true;
            _db.finishTransaction(this, true);
            _active = false;
            return DbResult::error(DbStatus::CommitFailed, result.message());
        }
    }

    _db.finishTransaction(this, true);
    _active = false;
    return DbResult::ok();
}

DbResult Transaction::beginStatement(TransactionSavepoint& out) {
    std::lock_guard<std::recursive_mutex> operationGuard(_db._operationMutex);
    DbResult allowed = _db.ensureWriteAllowed();
    if (!allowed.isOk()) return allowed;
    gxTransactionPageOverlayDestroy(&out.pageOverlay);
    const GxStatus cloneStatus = gxTransactionPageOverlayClone(
        &out.pageOverlay, &_pageOverlay);
    if (cloneStatus != GxStatus::Ok) {
        if (cloneStatus == GxStatus::OutOfMemory ||
            cloneStatus == GxStatus::UnsupportedAlignment) {
            incrementSaturated(&_pageOverlay.pages.stats.allocationFailures);
        }
        return transactionPageStatus(cloneStatus,
                                     "statement page snapshot allocation failed");
    }
    try {
        out.catalog = _db.catalog();
    } catch (const std::bad_alloc&) {
        incrementSaturated(&_pageOverlay.pages.stats.allocationFailures);
        gxTransactionPageOverlayDestroy(&out.pageOverlay);
        return DbResult::error(DbStatus::NoSpace,
                               "statement snapshot allocation failed");
    }
    out.nextPageId = _nextPageId;
    out.catalogChanged = _catalogChanged;
    return DbResult::ok();
}

DbResult Transaction::rollbackStatement(TransactionSavepoint& savepoint) {
    std::lock_guard<std::recursive_mutex> operationGuard(_db._operationMutex);
    DbResult allowed = _db.ensureWriteAllowed();
    if (!allowed.isOk()) return allowed;
    // The snapshot has already paid every allocation cost. Move restores the
    // page overlay without allocation; reject an unusable snapshot instead of
    // silently reporting an ordinary statement rollback.
    if (!_active) {
        return DbResult::error(DbStatus::RollbackFailed,
                               "transaction is not active during statement rollback");
    }
    const GxTransactionPageStats observedPages = _pageOverlay.pages.stats;
    const GxTransactionPageIndexStats observedIndex = _pageOverlay.index.stats;
    const GxStatus moveStatus = gxTransactionPageOverlayMove(
        &_pageOverlay, &savepoint.pageOverlay);
    if (moveStatus != GxStatus::Ok) {
        return DbResult::error(DbStatus::RollbackFailed,
                               "statement page snapshot could not be restored");
    }
    const size_t restoredBytes = _pageOverlay.pages.stats.currentBytes;
    _pageOverlay.pages.stats = observedPages;
    _pageOverlay.pages.stats.currentBytes = restoredBytes;
    _pageOverlay.index.stats = observedIndex;
    _db.catalog().swap(savepoint.catalog);
    _nextPageId = savepoint.nextPageId;
    _catalogChanged = savepoint.catalogChanged;
    // Table facades cache the resolved heap tail against this epoch. The page
    // overlay may have contained a newly allocated tail that was just removed.
    ++_db._dataEpoch;
    return DbResult::ok();
}

void Transaction::releaseStatement(const TransactionSavepoint&) {}

DbResult Transaction::rollback() {
    std::lock_guard<std::recursive_mutex> operationGuard(_db._operationMutex);
    DbResult allowed = _db.ensureWriteAllowed();
    if (!allowed.isOk() && allowed.status() != DbStatus::RecoveryRequired) return allowed;
    if (!_active) {
        return DbResult::error(DbStatus::NoActiveTransaction, "transaction is not active");
    }
    _db.catalog().swap(_catalogSnapshot);
    gxTransactionPageOverlayClear(&_pageOverlay);
    _catalogChanged = false;
    _db.finishTransaction(this, false);
    _active = false;
    return DbResult::ok();
}

} // namespace db
} // namespace gxos
