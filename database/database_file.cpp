#include "database_file.h"

#include <cstring>
#include <new>
#include <type_traits>
#include <utility>

#include "database_endian.h"
#include "portable/gx_allocator_hosted.h"
#include "portable/gx_page_codec.h"

namespace gxos {
namespace db {

namespace {

DbResult ownedPageStatus(GxStatus status, const char* operation) {
    switch (status) {
    case GxStatus::Ok:
        return DbResult::ok();
    case GxStatus::OutOfMemory:
        return DbResult::error(DbStatus::NoSpace, operation);
    case GxStatus::CorruptData:
        return DbResult::error(DbStatus::CorruptPage, operation);
    case GxStatus::InvalidArgument:
    case GxStatus::UnsupportedAlignment:
        return DbResult::error(DbStatus::InvalidArgument, operation);
    case GxStatus::ResourceLimit:
    case GxStatus::Overflow:
        return DbResult::error(DbStatus::NoSpace, operation);
    }
    return DbResult::error(DbStatus::Internal, operation);
}

std::vector<uint8_t> makeCatalogPayload() {
    // SQL2 root catalog header: empty catalog, next table id 1.
    std::vector<uint8_t> payload(kCatalogRootHeaderSize, 0);
    storeLe32(payload.data() + 0, kCatalogMagic);
    storeLe16(payload.data() + 4, kCatalogVersion);
    storeLe16(payload.data() + 6, 0);  // reserved
    storeLe32(payload.data() + 8, 0);  // tableCount
    storeLe32(payload.data() + 12, 1); // nextTableId
    storeLe32(payload.data() + 16, 0); // continuationCount
    storeLe32(payload.data() + 20, 0); // firstContinuationPageId
    storeLe32(payload.data() + 24, 0); // reserved
    storeLe32(payload.data() + 28, 0); // reserved
    return payload;
}

} // namespace

DatabaseFile::DatabaseFile()
    : _header(),
      _diagnostics(),
      _lastError(),
      _open(false),
      _readOnly(false),
      _headerDirty(false) {}

DatabaseFile::~DatabaseFile() {
    if (_open) {
        close();
    }
}

DatabaseFile::DatabaseFile(DatabaseFile&& other) noexcept
    : _file(std::move(other._file)),
      _header(other._header),
      _diagnostics(std::move(other._diagnostics)),
      _lastError(std::move(other._lastError)),
      _open(other._open),
      _readOnly(other._readOnly),
      _headerDirty(other._headerDirty) {
    other._open = false;
    other._readOnly = false;
    other._headerDirty = false;
}

DatabaseFile& DatabaseFile::operator=(DatabaseFile&& other) noexcept {
    if (this != &other) {
        if (_open) {
            close();
        }
        _file = std::move(other._file);
        _header = other._header;
        _diagnostics = std::move(other._diagnostics);
        _lastError = std::move(other._lastError);
        _open = other._open;
        _readOnly = other._readOnly;
        _headerDirty = other._headerDirty;
        other._open = false;
        other._readOnly = false;
        other._headerDirty = false;
    }
    return *this;
}

DbResult DatabaseFile::fail(DbStatus status, const std::string& message) {
    _lastError = DbResult::error(status, message);
    _diagnostics.state = status;
    _diagnostics.lastValidationFailure = _lastError.describe();
    _diagnostics.open = _open;
    _diagnostics.readOnly = _readOnly;
    return _lastError;
}

DbResult DatabaseFile::refreshDiagnostics() {
    _diagnostics.open = _open;
    _diagnostics.readOnly = _readOnly;
    _diagnostics.formatMajor = _header.formatMajor;
    _diagnostics.formatMinor = _header.formatMinor;
    _diagnostics.pageSize = _header.pageSize;
    _diagnostics.pageCount = _header.pageCount;
    _diagnostics.rootPageId = _header.rootPageId;
    _diagnostics.databaseId = formatDatabaseId(_header.databaseId);
    if (_file) {
        uint64_t fileSize = 0;
        DbResult sizeResult = _file->getSize(fileSize);
        if (!sizeResult.isOk()) {
            return fail(DbStatus::IoError,
                        "failed to query database file size: " + sizeResult.describe());
        }
        _diagnostics.fileSizeBytes = fileSize;
    } else {
        _diagnostics.fileSizeBytes = 0;
    }
    _diagnostics.state = _lastError.status();
    return DbResult::ok();
}

bool DatabaseFile::computePageOffset(uint64_t pageId, uint64_t& outOffset) const {
    if (pageId > kMaxPageCount) {
        return false;
    }
    uint64_t offset = 0;
    if (!checkedMulU64(pageId, static_cast<uint64_t>(_header.pageSize), offset)) {
        return false;
    }
    uint64_t end = 0;
    if (!checkedAddU64(offset, static_cast<uint64_t>(_header.pageSize), end)) {
        return false;
    }
    outOffset = offset;
    return true;
}

DbResult DatabaseFile::writeHeaderPage() {
    std::vector<uint8_t> page0(_header.pageSize, 0);
    _header.serialize(page0.data());
    if (!_file->writeAt(0, page0.data(), page0.size())) {
        return DbResult::error(DbStatus::IoError, "failed to write header page");
    }
    return DbResult::ok();
}

DbResult DatabaseFile::validateBootstrap(const GxOwnedPage& root) {
    if (!root.isValid() ||
        root.pageType() != static_cast<uint16_t>(PageType::Catalog)) {
        return DbResult::error(DbStatus::CorruptPage, "root page is not a catalog page");
    }
    if (root.payloadSize() < kCatalogPayloadSize) {
        return DbResult::error(DbStatus::CorruptPage, "catalog payload too small");
    }
    const uint8_t* payload = root.encodedBytes() + kPageHeaderSize;
    if (loadLe32(payload + 0) != kCatalogMagic) {
        return DbResult::error(DbStatus::CorruptPage, "catalog signature mismatch");
    }
    const uint16_t catalogVersion = loadLe16(payload + 4);
    if (catalogVersion == kCatalogVersionLegacy) {
        // SQL1 database: empty catalog, no tables.
        return DbResult::ok();
    }
    if (catalogVersion == kCatalogVersionV3) {
        if (root.payloadSize() < kCatalogV3RootHeaderSize) {
            return DbResult::error(DbStatus::CorruptPage, "catalog root header truncated");
        }
        return DbResult::ok();
    }
    if (catalogVersion == kCatalogVersionV4) {
        if (root.payloadSize() < kCatalogV4RootHeaderSize) {
            return DbResult::error(DbStatus::CorruptPage, "catalog v4 root header truncated");
        }
        return DbResult::ok();
    }
    if (catalogVersion != kCatalogVersion) {
        return DbResult::error(DbStatus::UnsupportedVersion,
                               "unsupported catalog version " +
                                   std::to_string(static_cast<unsigned>(catalogVersion)));
    }
    if (root.payloadSize() < kCatalogRootHeaderSize) {
        return DbResult::error(DbStatus::CorruptPage, "catalog root header truncated");
    }
    return DbResult::ok();
}

DbResult DatabaseFile::create(std::unique_ptr<IDatabaseFile> file,
                              const DatabaseCreateOptions& options,
                              std::unique_ptr<DatabaseFile>& out) {
    if (!file || !file->isOpen()) {
        return DbResult::error(DbStatus::InvalidArgument, "file must be open");
    }
    if (file->isReadOnly()) {
        return DbResult::error(DbStatus::InvalidArgument, "file must be writable");
    }
    if (!isSupportedPageSize(options.pageSize)) {
        return DbResult::error(DbStatus::InvalidArgument, "unsupported page size");
    }

    std::unique_ptr<DatabaseFile> db(new DatabaseFile());
    db->_file = std::move(file);
    db->_open = true;
    db->_readOnly = false;
    db->_headerDirty = false;

    uint8_t id[16];
    if (options.generateDatabaseId) {
        generateDatabaseId(id);
    } else {
        std::memcpy(id, options.databaseId, 16);
    }
    const uint64_t creationTime = options.creationTimeUnixNanos != 0
                                      ? options.creationTimeUnixNanos
                                      : currentUnixTimeNanos();
    db->_header = DatabaseHeader::makeDefault(options.pageSize, id, creationTime);

    // Write the bootstrap page first, then let flush() write the header last.
    DatabasePage root;
    root.pageId = kBootstrapPageId;
    root.type = PageType::Catalog;
    root.payload = makeCatalogPayload();
    root.payloadSize = static_cast<uint32_t>(root.payload.size());

    std::vector<uint8_t> rootBytes;
    DbResult result = root.serialize(rootBytes, options.pageSize);
    if (!result.isOk()) {
        db->_file->close();
        db->_open = false;
        return result;
    }

    uint64_t rootOffset = 0;
    if (!db->computePageOffset(kBootstrapPageId, rootOffset) ||
        !db->_file->writeAt(rootOffset, rootBytes.data(), rootBytes.size())) {
        db->_file->close();
        db->_open = false;
        return DbResult::error(DbStatus::IoError, "failed to write bootstrap page");
    }

    db->_headerDirty = true;
    result = db->flush();
    if (!result.isOk()) {
        db->_file->close();
        db->_open = false;
        return result;
    }

    result = db->refreshDiagnostics();
    if (!result.isOk()) {
        (void)db->_file->close();
        db->_open = false;
        return result;
    }
    out = std::move(db);
    return DbResult::ok();
}

DbResult DatabaseFile::open(std::unique_ptr<IDatabaseFile> file,
                            const DatabaseOpenOptions& options,
                            std::unique_ptr<DatabaseFile>& out) {
    if (!file || !file->isOpen()) {
        return DbResult::error(DbStatus::InvalidArgument, "file must be open");
    }

    std::unique_ptr<DatabaseFile> db(new DatabaseFile());
    db->_file = std::move(file);
    db->_open = true;
    db->_readOnly = options.readOnly;
    db->_headerDirty = false;

    uint64_t fileSize = 0;
    DbResult sizeResult = db->_file->getSize(fileSize);
    if (!sizeResult.isOk()) {
        return db->fail(DbStatus::IoError,
                        "failed to query database file size: " + sizeResult.describe());
    }
    db->_diagnostics.fileSizeBytes = fileSize;
    if (fileSize < kHeaderSize) {
        return db->fail(DbStatus::Truncated, "file smaller than database header");
    }

    uint8_t headerBytes[kHeaderSize];
    if (!db->_file->readAt(0, headerBytes, kHeaderSize)) {
        return db->fail(DbStatus::IoError, "failed to read database header");
    }

    DatabaseHeader header;
    DbResult result = DatabaseHeader::parse(headerBytes, kHeaderSize, header);
    if (!result.isOk()) {
        return db->fail(result.status(), result.message());
    }
    db->_header = header;

    const uint32_t pageSize = header.pageSize;

    uint64_t requiredBytes = 0;
    if (!checkedMulU64(header.pageCount, static_cast<uint64_t>(pageSize), requiredBytes)) {
        return db->fail(DbStatus::CorruptHeader, "page count overflows file size");
    }
    if (!options.deferPageValidationForWalRecovery) {
        result = db->validateOpenedPages(options.validateAllPages);
        if (!result.isOk()) {
            return result;
        }
    }

    db->_headerDirty = false;
    result = db->refreshDiagnostics();
    if (!result.isOk()) {
        return result;
    }
    out = std::move(db);
    return DbResult::ok();
}

DbResult DatabaseFile::getFileSize(uint64_t& outSize) {
    if (!_open || !_file) {
        return DbResult::error(DbStatus::NotOpen, "database file is not open");
    }
    DbResult result = _file->getSize(outSize);
    if (!result.isOk()) {
        return fail(DbStatus::IoError,
                    "failed to query database file size: " + result.describe());
    }
    return DbResult::ok();
}

DbResult DatabaseFile::validateOpenedPages(bool validateAllPages) {
    if (!_open || !_file) {
        return DbResult::error(DbStatus::NotOpen, "database file is not open");
    }
    uint64_t fileSize = 0;
    DbResult result = getFileSize(fileSize);
    if (!result.isOk()) return result;
    _diagnostics.fileSizeBytes = fileSize;

    uint64_t requiredBytes = 0;
    if (!checkedMulU64(_header.pageCount, static_cast<uint64_t>(_header.pageSize),
                       requiredBytes)) {
        return fail(DbStatus::CorruptHeader, "page count overflows file size");
    }
    if (fileSize < requiredBytes) {
        return fail(DbStatus::Truncated, "file smaller than allocated page count");
    }
    if (fileSize % _header.pageSize != 0) {
        return fail(DbStatus::CorruptHeader, "file size is not page aligned");
    }

    GxAllocator validationAllocator = {};
    GxStatus allocatorStatus = gxHostedAllocatorInit(
        &validationAllocator, _header.pageSize);
    if (allocatorStatus != GxStatus::Ok) {
        const DbResult mapped = ownedPageStatus(
            allocatorStatus, "page-validation allocator setup failed");
        return fail(mapped.status(), mapped.message());
    }

    GxOwnedPage page;
    allocatorStatus = page.init(&validationAllocator, _header.pageSize);
    if (allocatorStatus != GxStatus::Ok) {
        const DbResult mapped = ownedPageStatus(
            allocatorStatus, "page-validation owner setup failed");
        return fail(mapped.status(), mapped.message());
    }
    result = readOwnedPage(_header.rootPageId, page);
    if (!result.isOk()) return result;
    result = validateBootstrap(page);
    if (!result.isOk()) return fail(result.status(), result.message());

    if (validateAllPages) {
        for (uint64_t pageId = 1; pageId < _header.pageCount; ++pageId) {
            result = readOwnedPage(pageId, page);
            if (!result.isOk()) return result;
        }
    }
    return refreshDiagnostics();
}

DbResult DatabaseFile::close() {
    if (!_open) {
        return DbResult::ok();
    }
    DbResult result = DbResult::ok();
    if (!_readOnly && _headerDirty) {
        try {
            result = flush();
        } catch (const std::bad_alloc&) {
            result = DbResult(DbStatus::NoSpace, std::string());
        }
    }
    DbResult closeResult = _file->close();
    _open = false;
    _headerDirty = false;
    _diagnostics.open = false;
    return result.isOk() ? closeResult : result;
}

DbResult DatabaseFile::abandonForRecovery() {
    if (!_open) return DbResult::ok();
    DbResult result = _file ? _file->close() : DbResult::ok();
    _open = false;
    _headerDirty = false;
    _readOnly = false;
    return result;
}

DbResult DatabaseFile::readPage(uint64_t pageId, DatabasePage& out) {
    _lastError = DbResult::ok();
    if (!_open) {
        return fail(DbStatus::NotOpen, "database is not open");
    }
    if (pageId == kHeaderPageId) {
        return fail(DbStatus::InvalidArgument, "page 0 is the header page");
    }
    if (pageId >= _header.pageCount) {
        return fail(DbStatus::OutOfBounds, "page id outside allocated range");
    }

    GxAllocator allocator = {};
    GxStatus ownerStatus = gxHostedAllocatorInit(&allocator, _header.pageSize);
    if (ownerStatus != GxStatus::Ok) {
        const DbResult mapped = ownedPageStatus(
            ownerStatus, "page-read allocator setup failed");
        return fail(mapped.status(), mapped.message());
    }

    GxOwnedPage encoded;
    ownerStatus = encoded.init(&allocator, _header.pageSize);
    if (ownerStatus != GxStatus::Ok) {
        const DbResult mapped = ownedPageStatus(
            ownerStatus, "page-read owner setup failed");
        return fail(mapped.status(), mapped.message());
    }
    DbResult result = readOwnedPage(pageId, encoded);
    if (!result.isOk()) return result;

    DatabasePage page;
    try {
        result = DatabasePage::parse(encoded.encodedBytes(), encoded.byteCount(),
                                 _header.pageSize, pageId, page);
    } catch (const std::bad_alloc&) {
        return fail(DbStatus::NoSpace,
                    "hosted compatibility page payload allocation failed");
    }
    if (!result.isOk()) {
        return fail(result.status(), result.message());
    }

    static_assert(std::is_nothrow_move_assignable<DatabasePage>::value,
                  "compatibility page publication must not allocate");
    out = std::move(page);
    return DbResult::ok();
}

DbResult DatabaseFile::readOwnedPage(uint64_t pageId, GxOwnedPage& out) {
    _lastError = DbResult::ok();
    if (!_open || !_file || !_file->isOpen()) {
        return fail(DbStatus::NotOpen, "database file is not open");
    }
    if (!out.isConfiguredFor(_header.pageSize)) {
        return fail(DbStatus::InvalidArgument,
                    "caller-owned page has the wrong page-size configuration");
    }
    if (pageId == kHeaderPageId) {
        return fail(DbStatus::InvalidArgument, "page 0 is the header page");
    }
    if (pageId >= _header.pageCount) {
        return fail(DbStatus::OutOfBounds, "page id outside allocated range");
    }

    uint64_t offset = 0;
    uint64_t requiredEnd = 0;
    if (!computePageOffset(pageId, offset) ||
        !checkedAddU64(offset, static_cast<uint64_t>(_header.pageSize),
                       requiredEnd)) {
        return fail(DbStatus::OutOfBounds, "page offset overflow");
    }

    uint64_t sourceSize = 0;
    DbResult sizeResult = _file->getSize(sourceSize);
    if (!sizeResult.isOk()) {
        return fail(DbStatus::IoError,
                    "failed to query source page extent: " + sizeResult.describe());
    }
    if (sourceSize < requiredEnd) {
        return fail(DbStatus::Truncated,
                    "physical database extent does not contain the requested page");
    }

    void* allocation = nullptr;
    const GxAllocator& destinationAllocator = out.allocator();
    GxStatus allocationStatus = gxAllocatorAllocate(
        &destinationAllocator, _header.pageSize, 1, &allocation);
    if (allocationStatus != GxStatus::Ok) {
        const DbResult mapped = ownedPageStatus(
            allocationStatus, "caller-owned page allocation failed");
        return fail(mapped.status(), mapped.message());
    }

    uint8_t* image = static_cast<uint8_t*>(allocation);
    if (!_file->readAt(offset, image, _header.pageSize)) {
        gxAllocatorFree(&destinationAllocator, image);
        return fail(DbStatus::IoError, "failed to read complete page image");
    }

    const GxStatus adoptStatus = out.adoptEncodedBytes(
        &destinationAllocator, image, _header.pageSize, pageId);
    if (adoptStatus != GxStatus::Ok) {
        gxAllocatorFree(&destinationAllocator, image);
        const DbResult mapped = ownedPageStatus(
            adoptStatus, "source page image failed validation or adoption");
        return fail(mapped.status(), mapped.message());
    }
    return DbResult::ok();
}

DbResult DatabaseFile::readPageImage(uint64_t pageId, uint8_t* image,
                                     uint32_t imageSize) {
    _lastError = DbResult::ok();
    if (!_open) {
        return fail(DbStatus::NotOpen, "database is not open");
    }
    if (pageId == kHeaderPageId) {
        return fail(DbStatus::InvalidArgument, "page 0 is the header page");
    }
    if (pageId >= _header.pageCount) {
        return fail(DbStatus::OutOfBounds, "page id outside allocated range");
    }
    if (image == nullptr || imageSize != _header.pageSize) {
        return fail(DbStatus::InvalidArgument, "page image has an invalid extent");
    }

    uint64_t offset = 0;
    if (!computePageOffset(pageId, offset)) {
        return fail(DbStatus::OutOfBounds, "page offset overflow");
    }
    if (!_file->readAt(offset, image, imageSize)) {
        return fail(DbStatus::IoError, "failed to read page image");
    }

    GxDatabasePageInfo info = {};
    const GxStatus inspectStatus = gxDatabasePageInspect(
        image, imageSize, _header.pageSize, pageId, &info);
    if (inspectStatus != GxStatus::Ok) {
        return fail(inspectStatus == GxStatus::CorruptData
                        ? DbStatus::CorruptPage
                        : DbStatus::InvalidArgument,
                    "page image failed validation");
    }
    return DbResult::ok();
}

DbResult DatabaseFile::writePage(const DatabasePage& page) {
    _lastError = DbResult::ok();
    if (!_open) {
        return fail(DbStatus::NotOpen, "database is not open");
    }
    if (_readOnly) {
        return fail(DbStatus::ReadOnly, "database opened read-only");
    }
    if (page.pageId == kHeaderPageId || page.pageId >= _header.pageCount) {
        return fail(DbStatus::OutOfBounds, "page id outside allocated range");
    }

    std::vector<uint8_t> bytes;
    DbResult result = page.serialize(bytes, _header.pageSize);
    if (!result.isOk()) {
        return fail(result.status(), result.message());
    }

    uint64_t offset = 0;
    if (!computePageOffset(page.pageId, offset)) {
        return fail(DbStatus::OutOfBounds, "page offset overflow");
    }
    if (!_file->writeAt(offset, bytes.data(), bytes.size())) {
        return fail(DbStatus::IoError, "failed to write page");
    }
    return DbResult::ok();
}

DbResult DatabaseFile::writePageImage(uint64_t pageId, const uint8_t* image,
                                      uint32_t imageSize) {
    _lastError = DbResult::ok();
    if (!_open) {
        return fail(DbStatus::NotOpen, "database is not open");
    }
    if (_readOnly) {
        return fail(DbStatus::ReadOnly, "database opened read-only");
    }
    if (pageId == kHeaderPageId || pageId >= _header.pageCount) {
        return fail(DbStatus::OutOfBounds, "page id outside allocated range");
    }
    if (image == nullptr || imageSize != _header.pageSize) {
        return fail(DbStatus::InvalidArgument,
                    "recovery page image has an invalid extent");
    }

    GxDatabasePageInfo info = {};
    const GxStatus inspectStatus = gxDatabasePageInspect(
        image, imageSize, _header.pageSize, pageId, &info);
    if (inspectStatus != GxStatus::Ok) {
        return fail(inspectStatus == GxStatus::CorruptData
                        ? DbStatus::CorruptPage
                        : DbStatus::InvalidArgument,
                    "recovery page image failed validation");
    }

    uint64_t offset = 0;
    if (!computePageOffset(pageId, offset)) {
        return fail(DbStatus::OutOfBounds, "page offset overflow");
    }
    if (!_file->writeAt(offset, image, imageSize)) {
        return fail(DbStatus::IoError, "failed to write recovered page image");
    }
    return DbResult::ok();
}

DbResult DatabaseFile::allocatePage(PageType type, uint64_t& outPageId) {
    _lastError = DbResult::ok();
    if (!_open) {
        return fail(DbStatus::NotOpen, "database is not open");
    }
    if (_readOnly) {
        return fail(DbStatus::ReadOnly, "database opened read-only");
    }

    const uint64_t newPageId = _header.pageCount;
    if (newPageId >= kMaxPageCount) {
        return fail(DbStatus::NoSpace, "database reached the page count limit");
    }

    DatabasePage page;
    page.pageId = newPageId;
    page.type = type;
    page.flags = 0;
    page.payloadSize = 0;
    page.generation = 0;

    std::vector<uint8_t> bytes;
    DbResult result = page.serialize(bytes, _header.pageSize);
    if (!result.isOk()) {
        return fail(result.status(), result.message());
    }

    uint64_t offset = 0;
    if (!computePageOffset(newPageId, offset)) {
        return fail(DbStatus::NoSpace, "page offset overflow");
    }
    if (!_file->writeAt(offset, bytes.data(), bytes.size())) {
        return fail(DbStatus::IoError, "failed to write allocated page");
    }

    _header.pageCount = newPageId + 1;
    _headerDirty = true;
    outPageId = newPageId;
    return refreshDiagnostics();
}

DbResult DatabaseFile::setPageCount(uint64_t pageCount) {
    _lastError = DbResult::ok();
    if (!_open) {
        return fail(DbStatus::NotOpen, "database is not open");
    }
    if (_readOnly) {
        return fail(DbStatus::ReadOnly, "database opened read-only");
    }
    if (pageCount < 2 || pageCount > kMaxPageCount) {
        return fail(DbStatus::CorruptHeader, "page count outside policy range");
    }
    if (pageCount < _header.pageCount) {
        return fail(DbStatus::InvalidArgument, "page count cannot shrink");
    }
    _header.pageCount = pageCount;
    _headerDirty = true;
    return refreshDiagnostics();
}

DbResult DatabaseFile::applyHeaderImage(const DatabaseHeader& image) {
    _lastError = DbResult::ok();
    if (!_open) {
        return fail(DbStatus::NotOpen, "database is not open");
    }
    if (_readOnly) {
        return fail(DbStatus::ReadOnly, "database opened read-only");
    }
    if (image.pageSize != _header.pageSize) {
        return fail(DbStatus::CorruptHeader, "WAL header page size does not match database");
    }
    if (image.pageCount < 2 || image.pageCount > kMaxPageCount) {
        return fail(DbStatus::CorruptHeader, "WAL header page count outside policy range");
    }
    if (image.rootPageId < 1 || image.rootPageId >= image.pageCount) {
        return fail(DbStatus::CorruptHeader, "WAL root page id outside allocated range");
    }
    _header.pageCount = image.pageCount;
    _header.rootPageId = image.rootPageId;
    _headerDirty = true;
    return refreshDiagnostics();
}

DbResult DatabaseFile::flush() {
    _lastError = DbResult::ok();
    if (!_open) {
        return fail(DbStatus::NotOpen, "database is not open");
    }
    if (_readOnly) {
        return DbResult::ok();
    }

    if (_headerDirty) {
        DbResult result = writeHeaderPage();
        if (!result.isOk()) {
            return fail(result.status(), result.message());
        }
        _headerDirty = false;
    }

    if (!_file->flush()) {
        return fail(DbStatus::IoError, "failed to flush database file");
    }
    DbResult diagnosticsResult = refreshDiagnostics();
    if (!diagnosticsResult.isOk()) {
        return diagnosticsResult;
    }
    return DbResult::ok();
}

} // namespace db
} // namespace gxos
