#pragma once
#include "portable/gx_native_file_port.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

// Host-backed implementation of the native callback ABI for interoperability
// tests. A handle is consumed on close, including when fclose reports failure.
namespace sql_test_host {
static FILE* files[8] = {};
inline int32_t status(gxos::db::NativeFileStatus s) { return static_cast<int32_t>(s); }
inline int32_t open(const char* path, int32_t mode, uint8_t truncate, uint32_t* out) {
    if (!path || !out || mode < 0 || mode > 2) return status(gxos::db::NativeFileStatus::InvalidArgument);
    FILE* existing = fopen(path, "rb");
    bool present = existing != nullptr;
    if (existing) fclose(existing);
    if (mode == 2 && present && !truncate) return status(gxos::db::NativeFileStatus::AlreadyExists);
    if (mode != 2 && !present) return status(gxos::db::NativeFileStatus::NotFound);
    size_t i = 0; while (i < 8 && files[i]) ++i;
    if (i == 8) return status(gxos::db::NativeFileStatus::ResourceLimit);
    files[i] = fopen(path, mode == 0 ? "rb" : mode == 1 ? "r+b" : "w+b");
    if (!files[i]) return status(gxos::db::NativeFileStatus::Io);
    *out = static_cast<uint32_t>(i); return 0;
}
inline FILE* file(uint32_t h) { return h < 8 ? files[h] : nullptr; }
inline int seek(FILE* f, uint64_t pos, int origin) {
    if (!f || pos > INT64_MAX) return -1;
#ifdef _WIN32
    return _fseeki64(f, static_cast<int64_t>(pos), origin);
#else
    return fseeko(f, static_cast<off_t>(pos), origin);
#endif
}
inline int32_t size(uint32_t h, uint64_t* out) {
    FILE* f = file(h);
    if (!out || seek(f, 0, SEEK_END)) return status(gxos::db::NativeFileStatus::Io);
#ifdef _WIN32
    int64_t n = _ftelli64(f);
#else
    off_t n = ftello(f);
#endif
    if (n < 0) return status(gxos::db::NativeFileStatus::Io);
    *out = static_cast<uint64_t>(n); return 0;
}
inline int32_t read(uint32_t h, uint64_t at, void* p, size_t n) {
    FILE* f = file(h);
    if (seek(f, at, SEEK_SET) || fread(p, 1, n, f) != n) return status(gxos::db::NativeFileStatus::ShortRead);
    return 0;
}
inline int32_t write(uint32_t h, uint64_t at, const void* p, size_t n) {
    FILE* f = file(h);
    if (seek(f, at, SEEK_SET) || fwrite(p, 1, n, f) != n) return status(gxos::db::NativeFileStatus::ShortWrite);
    return 0;
}
inline int32_t truncate(uint32_t h, uint64_t n) {
    FILE* f = file(h); if (!f || n > INT64_MAX || fflush(f)) return status(gxos::db::NativeFileStatus::Io);
#ifdef _WIN32
    int r = _chsize_s(_fileno(f), n);
#else
    int r = ftruncate(fileno(f), static_cast<off_t>(n));
#endif
    return r ? status(gxos::db::NativeFileStatus::Io) : 0;
}
inline int32_t flush(uint32_t h) {
    FILE* f = file(h); if (!f || fflush(f)) return status(gxos::db::NativeFileStatus::Io);
#ifdef _WIN32
    int r = _commit(_fileno(f));
#else
    int r = fsync(fileno(f));
#endif
    return r ? status(gxos::db::NativeFileStatus::Io) : 0;
}
inline int32_t close(uint32_t h) {
    FILE* f = file(h); if (!f) return status(gxos::db::NativeFileStatus::StaleHandle);
    files[h] = nullptr; return fclose(f) ? status(gxos::db::NativeFileStatus::Io) : 0;
}
inline int32_t exists(const char* path, uint8_t* out) {
    struct stat st;
    if (!path || !out) return status(gxos::db::NativeFileStatus::InvalidArgument);
    *out = stat(path, &st) == 0 ? 1 : 0; return 0;
}
inline int32_t remove(const char* path) { return ::remove(path) ? status(gxos::db::NativeFileStatus::Io) : 0; }
inline gxos::db::NativeDatabaseFileApi api() {
    gxos::db::NativeDatabaseFileApi a = {open, size, read, write, truncate, flush, close, exists, remove};
    return a;
}
} // namespace sql_test_host
