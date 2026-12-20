#include "../database/database_header.h"
#include "../database/database_checksum.h"
#include "../database/database_endian.h"
#include <string.h>
#include "../database/portable/gx_native_file_port.h"

using namespace gxos::db;

namespace {
using namespace gxos::db;
uint8_t bytes[16];
bool failFlush = false, failClose = false, shortWrite = false;
unsigned closes = 0, writes = 0;
int32_t status(NativeFileStatus s) { return static_cast<int32_t>(s); }
int32_t testOpen(const char*, int32_t, uint8_t, NativeFileHandle* h) {
    *h = 7; return status(NativeFileStatus::Ok);
}
int32_t testSize(NativeFileHandle, uint64_t* n) { *n = sizeof(bytes); return 0; }
int32_t testRead(NativeFileHandle, uint64_t o, void* p, size_t n) {
    if (o > sizeof(bytes) || n > sizeof(bytes)-o) return status(NativeFileStatus::ShortRead);
    if (n) memcpy(p, bytes+o, n);
    return 0;
}
int32_t testWrite(NativeFileHandle, uint64_t o, const void* p, size_t n) {
    ++writes;
    if (shortWrite || o > sizeof(bytes) || n > sizeof(bytes)-o)
        return status(NativeFileStatus::ShortWrite);
    if (n) memcpy(bytes+o, p, n);
    return 0;
}
int32_t testResize(NativeFileHandle, uint64_t) { return 0; }
int32_t testFlush(NativeFileHandle) { return failFlush ? status(NativeFileStatus::Io) : 0; }
int32_t testClose(NativeFileHandle) { ++closes; return failClose ? status(NativeFileStatus::Io) : 0; }
int32_t testExists(const char*, uint8_t* e) { *e = 1; return 0; }
int32_t testRemove(const char*) { return 0; }
int testPort() {
    NativeDatabaseFileApi api = {testOpen, testSize, testRead, testWrite, testResize,
                                 testFlush, testClose, testExists, testRemove};
    NativeFilePort port(api);
    if (port.open("db", NativeFileOpenMode::ReadWrite, false) != 0) return 1;
    uint8_t value = 42, read = 0;
    if (!port.writeAt(3, &value, 1) || !port.readAt(3, &read, 1) || read != value) return 2;
    unsigned before = writes;
    if (port.writeAt(UINT64_MAX, &value, 1) || writes != before) return 3;
    shortWrite = true;
    if (port.writeAt(0, &value, 1)) return 4;
    shortWrite = false;
    failFlush = true;
    if (port.flush()) return 5;
    failFlush = false;
    failClose = true;
    if (port.close() == 0 || port.isOpen() || closes != 1) return 6;
    failClose = false;
    if (port.close() != 0 || closes != 1) return 7;
    if (port.open("db", NativeFileOpenMode::ReadOnly, false) != 0 ||
        port.writeAt(0, &value, 1) || port.truncateTo(0)) return 8;
    return 0;
}
}

int main() {
    if (testPort() != 0) return 10;
    const uint8_t sample[] = {'1','2','3','4','5','6','7','8','9'};
    if (crc32(sample, sizeof(sample)) != 0xCBF43926u) return 1;
    uint8_t id[16] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};
    DatabaseHeader header = DatabaseHeader::makeDefault(4096, id, 123456789);
    uint8_t bytes[kHeaderSize];
    header.serialize(bytes);
    if (memcmp(bytes, kFileMagic, 8) != 0) return 2;
    if (loadLe64(bytes + header_offset::CreationTime) != 123456789) return 3;
    DatabaseHeader parsed;
    if (!DatabaseHeader::parse(bytes, sizeof(bytes), parsed).isOk()) return 4;
    if (memcmp(parsed.databaseId, id, 16) || parsed.creationTimeUnixNanos != 123456789) return 5;
    if (DatabaseHeader::parse(bytes, sizeof(bytes)-1, parsed).status() != DbStatus::Truncated) return 6;
    bytes[header_offset::DatabaseId] ^= 1;
    if (DatabaseHeader::parse(bytes, sizeof(bytes), parsed).status() != DbStatus::CorruptHeader) return 7;
    header.serialize(bytes);
    storeLe16(bytes + header_offset::FormatMajor, 99);
    if (DatabaseHeader::parse(bytes, sizeof(bytes), parsed).status() != DbStatus::UnsupportedVersion) return 8;
#ifdef GXOS_SQL_FREESTANDING
    char longMessage[200];
    for (size_t i = 0; i < sizeof(longMessage)-1; ++i) longMessage[i] = 'x';
    longMessage[sizeof(longMessage)-1] = 0;
    DbResult failure = DbResult::error(DbStatus::NoSpace, longMessage);
    longMessage[0] = 'z';
    if (failure.status() != DbStatus::NoSpace || strlen(failure.message()) != 95 ||
        failure.message()[0] != 'x') return 9;
#endif
    return 0;
}
