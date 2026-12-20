#include "database_native_io.h"

#include <utility>

namespace gxos {
namespace db {
namespace {

DbResult bridgeError(int32_t status, const char* operation) {
    const char* detail = "native file operation failed";
    DbStatus dbStatus = DbStatus::IoError;
    switch (static_cast<NativeFileStatus>(status)) {
    case NativeFileStatus::Ok:
        return DbResult::ok();
    case NativeFileStatus::NotFound:
        dbStatus = DbStatus::NotDatabase; detail = "native file was not found"; break;
    case NativeFileStatus::AlreadyExists:
        dbStatus = DbStatus::AlreadyExists; detail = "native file already exists"; break;
    case NativeFileStatus::InvalidArgument:
    case NativeFileStatus::InvalidName:
    case NativeFileStatus::IsDirectory:
        dbStatus = DbStatus::InvalidArgument; detail = "native file argument is invalid"; break;
    case NativeFileStatus::StaleHandle:
        dbStatus = DbStatus::NotOpen; detail = "native file handle is stale"; break;
    case NativeFileStatus::ReadOnly:
        dbStatus = DbStatus::ReadOnly; detail = "native file is read-only"; break;
    case NativeFileStatus::NoSpace:
        dbStatus = DbStatus::NoSpace; detail = "native filesystem has no space"; break;
    case NativeFileStatus::NotSupported:
    case NativeFileStatus::ResourceLimit:
        dbStatus = DbStatus::OutOfBounds; detail = "native operation exceeds supported range"; break;
    case NativeFileStatus::Busy:
        dbStatus = DbStatus::Internal; detail = "native file resources are busy"; break;
    case NativeFileStatus::Corrupt:
        dbStatus = DbStatus::IoError; detail = "native filesystem metadata is corrupt"; break;
    case NativeFileStatus::ShortRead:
        dbStatus = DbStatus::Truncated; detail = "native file returned a short read"; break;
    case NativeFileStatus::ShortWrite:
        dbStatus = DbStatus::IoError; detail = "native file returned a short write"; break;
    case NativeFileStatus::IoTimeout:
        dbStatus = DbStatus::IoError; detail = "native file operation timed out"; break;
    case NativeFileStatus::Io:
    default:
        break;
    }
    return DbResult::error(dbStatus, std::string(operation) + ": " + detail +
                           " (bridge status " + std::to_string(status) + ")");
}

bool completeApi(const NativeDatabaseFileApi& api) {
    return api.open && api.getSize && api.readAt && api.writeAt &&
        api.truncateTo && api.flush && api.close && api.exists && api.remove;
}

DbResult invalidApi(const char* operation) {
    return DbResult::error(DbStatus::Internal,
                           std::string(operation) + ": native bridge API is incomplete");
}

} // namespace

NativeDatabaseFile::NativeDatabaseFile(const NativeDatabaseFileApi& api)
    : _api(api), _port(api) {}

NativeDatabaseFile::~NativeDatabaseFile() {
    (void)close();
}

DbResult NativeDatabaseFile::open(const std::string& path, FileOpenMode mode,
                                  bool truncateExisting) {
    DbResult closed = close();
    if (!closed.isOk()) return closed;
    if (!completeApi(_api)) return invalidApi("open");
    if (path.empty()) return DbResult::error(DbStatus::InvalidArgument, "empty file path");

    NativeFileOpenMode nativeMode;
    switch (mode) {
    case FileOpenMode::ReadOnly: nativeMode = NativeFileOpenMode::ReadOnly; break;
    case FileOpenMode::ReadWrite: nativeMode = NativeFileOpenMode::ReadWrite; break;
    case FileOpenMode::Create: nativeMode = NativeFileOpenMode::Create; break;
    default:
        return DbResult::error(DbStatus::InvalidArgument, "unknown native file open mode");
    }
    DbResult result = bridgeError(_port.open(path.c_str(), nativeMode, truncateExisting), "open");
    if (result.isOk()) _path = path;
    return result;
}

DbResult NativeDatabaseFile::close() {
    return bridgeError(_port.close(), "close");
}

DbResult NativeDatabaseFile::getSize(uint64_t& outSize) {
    if (!isOpen()) return DbResult::error(DbStatus::NotOpen, "size: file is not open");
    return bridgeError(_port.getSize(outSize), "size");
}

bool NativeDatabaseFile::readAt(uint64_t offset, void* buffer, size_t length) {
    return _port.readAt(offset, buffer, length);
}

bool NativeDatabaseFile::writeAt(uint64_t offset, const void* buffer, size_t length) {
    return _port.writeAt(offset, buffer, length);
}

bool NativeDatabaseFile::truncateTo(uint64_t size) {
    return _port.truncateTo(size);
}

bool NativeDatabaseFile::flush() {
    return _port.flush();
}

std::unique_ptr<IDatabaseFile> NativeDatabaseFileSystem::createFile() {
    return std::unique_ptr<IDatabaseFile>(new NativeDatabaseFile(_api));
}

DbResult NativeDatabaseFileSystem::exists(const std::string& path, bool& outExists) {
    outExists = false;
    if (!completeApi(_api)) return invalidApi("exists");
    if (path.empty()) return DbResult::error(DbStatus::InvalidArgument, "empty file path");
    uint8_t exists = 0;
    DbResult result = bridgeError(_api.exists(path.c_str(), &exists), "exists");
    if (!result.isOk()) return result;
    if (exists > 1) return DbResult::error(DbStatus::Internal, "exists: invalid bridge boolean");
    outExists = exists != 0;
    return DbResult::ok();
}

DbResult NativeDatabaseFileSystem::remove(const std::string& path) {
    if (!completeApi(_api)) return invalidApi("remove");
    if (path.empty()) return DbResult::error(DbStatus::InvalidArgument, "empty file path");
    return bridgeError(_api.remove(path.c_str()), "remove");
}

} // namespace db
} // namespace gxos
