#pragma once

#include "database_header.h"
#include "portable/gx_transaction_page_overlay.h"

namespace gxos { namespace db {

// Shared SQL3 commit protocol. The caller owns rollback and publication.
// No page may be published until this function returns success.
class CommitWalWriter {
public:
    virtual DbResult begin(uint64_t id) = 0;
    virtual DbResult page(uint64_t id, uint64_t pageId, const uint8_t* image,
                          size_t size) = 0;
    virtual DbResult header(uint64_t id, const DatabaseHeader& image) = 0;
    virtual DbResult commit(uint64_t id) = 0;
    virtual DbResult sync() = 0;
protected:
    ~CommitWalWriter() = default;
};

inline DbResult writeCommitWal(CommitWalWriter& wal, uint64_t id,
                               const GxTransactionPageOverlay& pages,
                               const DatabaseHeader* header, uint32_t pageSize) {
    DbResult r = wal.begin(id);
    if (!r.isOk()) return r;
    for (size_t i = 0; i < gxTransactionPageOverlayCount(&pages); ++i) {
        const GxTransactionPageEntry* p = gxTransactionPageOverlayAt(&pages, i);
        if (!p || !p->image) return DbResult::error(DbStatus::Internal, "incomplete transaction page");
        r = wal.page(id, p->pageId, p->image, pageSize);
        if (!r.isOk()) return r;
    }
    if (header) {
        r = wal.header(id, *header);
        if (!r.isOk()) return r;
    }
    r = wal.commit(id);
    return r.isOk() ? wal.sync() : r;
}

}} // namespace gxos::db
