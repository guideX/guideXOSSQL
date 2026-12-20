#include "database_wal_codec.h"

namespace gxos { namespace db {
namespace {
const uint8_t magic[8] = {'G','X','W','A','L','\r','\n',0x1a};
uint32_t headerCrc(const uint8_t* p) {
    uint32_t c = crc32Init();
    const uint8_t zero[4] = {};
    c = crc32Update(c, p, 56);
    c = crc32Update(c, zero, 4);
    return crc32Final(crc32Update(c, p + 60, 4));
}
}
void encodeSqlWalHeader(uint8_t* out, uint32_t pageSize, const uint8_t id[16],
                        uint64_t generation, uint64_t lastTransaction) {
    for (size_t i = 0; i < kSqlWalHeaderSize; ++i) out[i] = 0;
    for (size_t i = 0; i < 8; ++i) out[i] = magic[i];
    storeLe16(out + 8, 1);
    storeLe16(out + 10, kSqlWalHeaderSize);
    storeLe32(out + 12, pageSize);
    for (size_t i = 0; i < 16; ++i) out[16 + i] = id[i];
    storeLe64(out + 32, generation);
    storeLe64(out + 40, lastTransaction);
    storeLe32(out + 56, headerCrc(out));
}
DbResult decodeSqlWalHeader(const uint8_t* p, uint32_t pageSize,
                            const uint8_t id[16], uint64_t& generation,
                            uint64_t& lastTransaction) {
    if (!p || !id) return DbResult::error(DbStatus::InvalidArgument, "null WAL header");
    for (size_t i = 0; i < 8; ++i)
        if (p[i] != magic[i]) return DbResult::error(DbStatus::WalCorrupt, "WAL signature mismatch");
    if (loadLe16(p + 8) != 1) return DbResult::error(DbStatus::WalUnsupportedVersion, "unsupported WAL version");
    if (loadLe16(p + 10) != kSqlWalHeaderSize || loadLe32(p + 56) != headerCrc(p))
        return DbResult::error(DbStatus::WalCorrupt, "invalid WAL header");
    if (loadLe32(p + 12) != pageSize) return DbResult::error(DbStatus::WalDatabaseMismatch, "WAL page size mismatch");
    for (size_t i = 0; i < 16; ++i)
        if (p[16 + i] != id[i]) return DbResult::error(DbStatus::WalDatabaseMismatch, "WAL identity mismatch");
    generation = loadLe64(p + 32);
    lastTransaction = loadLe64(p + 40);
    return DbResult::ok();
}
}} // namespace gxos::db
