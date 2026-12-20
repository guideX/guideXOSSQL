#pragma once

#include <stddef.h>
#include <stdint.h>
#include <memory>
#include <string>

#include "database_io.h"
#include "portable/gx_native_file_port.h"

namespace gxos {
namespace db {

class NativeDatabaseFile : public IDatabaseFile {
public:
    explicit NativeDatabaseFile(const NativeDatabaseFileApi& api);
    ~NativeDatabaseFile() override;

    NativeDatabaseFile(const NativeDatabaseFile&) = delete;
    NativeDatabaseFile& operator=(const NativeDatabaseFile&) = delete;

    DbResult open(const std::string& path, FileOpenMode mode,
                  bool truncateExisting) override;
    DbResult close() override;
    bool isOpen() const override { return _port.isOpen(); }
    bool isReadOnly() const override { return _port.isReadOnly(); }
    DbResult getSize(uint64_t& outSize) override;
    bool readAt(uint64_t offset, void* buffer, size_t length) override;
    bool writeAt(uint64_t offset, const void* buffer, size_t length) override;
    bool truncateTo(uint64_t size) override;
    bool flush() override;
    const std::string& path() const override { return _path; }

private:
    const NativeDatabaseFileApi _api;
    NativeFilePort _port;
    std::string _path;
};

class NativeDatabaseFileSystem : public IDatabaseFileSystem {
public:
    explicit NativeDatabaseFileSystem(const NativeDatabaseFileApi& api) : _api(api) {}
    std::unique_ptr<IDatabaseFile> createFile() override;
    DbResult exists(const std::string& path, bool& outExists) override;
    DbResult remove(const std::string& path) override;

private:
    const NativeDatabaseFileApi _api;
};

} // namespace db
} // namespace gxos
