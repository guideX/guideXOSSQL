#ifndef GX_SQL_NATIVE_FILE_PORT_H
#define GX_SQL_NATIVE_FILE_PORT_H

#include <stddef.h>
#include <stdint.h>

// Version 1 of the SQL native file boundary. The callback table is copied.
// Callbacks and their backing service must remain valid until all files close.
// Calls on a handle must be serialized by the session owner.
namespace gxos {
namespace db {

enum class NativeFileStatus : int32_t {
    Ok = 0, NotFound = 1, AlreadyExists = 2, InvalidArgument = 3,
    InvalidName = 4, StaleHandle = 5, IsDirectory = 6, ReadOnly = 7,
    NoSpace = 8, NotSupported = 9, ResourceLimit = 10, Busy = 11,
    Corrupt = 12, ShortRead = 13, ShortWrite = 14, IoTimeout = 15, Io = 16
};

enum class NativeFileOpenMode : int32_t {
    ReadOnly = 0, ReadWrite = 1, Create = 2
};

typedef uint32_t NativeFileHandle;
static const NativeFileHandle kInvalidNativeFileHandle = 0xFFFFFFFFu;
static const uint32_t kNativeDatabaseFilePortVersion = 1;

struct NativeDatabaseFileApi {
    int32_t (*open)(const char*, int32_t, uint8_t, NativeFileHandle*);
    int32_t (*getSize)(NativeFileHandle, uint64_t*);
    int32_t (*readAt)(NativeFileHandle, uint64_t, void*, size_t);
    int32_t (*writeAt)(NativeFileHandle, uint64_t, const void*, size_t);
    int32_t (*truncateTo)(NativeFileHandle, uint64_t);
    int32_t (*flush)(NativeFileHandle);
    int32_t (*close)(NativeFileHandle);
    int32_t (*exists)(const char*, uint8_t*);
    int32_t (*remove)(const char*);
};

// A successful open transfers one handle. Close consumes it even on failure.
// Read and write callbacks report Ok only for complete positional transfers.
// Flush must implement the provider's durability barrier.
class NativeFilePort {
public:
    explicit NativeFilePort(const NativeDatabaseFileApi& api)
        : _api(api), _handle(kInvalidNativeFileHandle), _readOnly(false) {}
    ~NativeFilePort() { if (isOpen()) (void)close(); }
    NativeFilePort(const NativeFilePort&) = delete;
    NativeFilePort& operator=(const NativeFilePort&) = delete;

    bool complete() const {
        return _api.open && _api.getSize && _api.readAt && _api.writeAt &&
            _api.truncateTo && _api.flush && _api.close && _api.exists && _api.remove;
    }
    bool isOpen() const { return _handle != kInvalidNativeFileHandle; }
    bool isReadOnly() const { return _readOnly; }

    int32_t open(const char* path, NativeFileOpenMode mode, bool truncateExisting) {
        int32_t result = close();
        if (result != code(NativeFileStatus::Ok)) return result;
        if (!complete()) return code(NativeFileStatus::NotSupported);
        if (!path || !*path || (mode != NativeFileOpenMode::ReadOnly &&
            mode != NativeFileOpenMode::ReadWrite && mode != NativeFileOpenMode::Create))
            return code(NativeFileStatus::InvalidArgument);
        NativeFileHandle handle = kInvalidNativeFileHandle;
        result = _api.open(path, static_cast<int32_t>(mode), truncateExisting ? 1 : 0, &handle);
        if (result != code(NativeFileStatus::Ok)) return result;
        if (handle == kInvalidNativeFileHandle) return code(NativeFileStatus::Io);
        _handle = handle;
        _readOnly = mode == NativeFileOpenMode::ReadOnly;
        return result;
    }
    int32_t close() {
        if (!isOpen()) return code(NativeFileStatus::Ok);
        NativeFileHandle handle = _handle;
        _handle = kInvalidNativeFileHandle;
        _readOnly = false;
        return _api.close ? _api.close(handle) : code(NativeFileStatus::NotSupported);
    }
    int32_t getSize(uint64_t& size) {
        if (!isOpen()) return code(NativeFileStatus::StaleHandle);
        return _api.getSize(_handle, &size);
    }
    bool readAt(uint64_t offset, void* data, size_t size) {
        return isOpen() && validRange(offset, data, size) &&
            _api.readAt(_handle, offset, data, size) == code(NativeFileStatus::Ok);
    }
    bool writeAt(uint64_t offset, const void* data, size_t size) {
        return isOpen() && !_readOnly && validRange(offset, data, size) &&
            _api.writeAt(_handle, offset, data, size) == code(NativeFileStatus::Ok);
    }
    bool truncateTo(uint64_t size) {
        return isOpen() && !_readOnly &&
            _api.truncateTo(_handle, size) == code(NativeFileStatus::Ok);
    }
    bool flush() {
        return isOpen() && _api.flush(_handle) == code(NativeFileStatus::Ok);
    }
private:
    static int32_t code(NativeFileStatus status) { return static_cast<int32_t>(status); }
    static bool validRange(uint64_t offset, const void* data, size_t size) {
        return (data || size == 0) && size <= UINT64_MAX - offset;
    }
    NativeDatabaseFileApi _api;
    NativeFileHandle _handle;
    bool _readOnly;
};

} // namespace db
} // namespace gxos

#endif
