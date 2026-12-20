#pragma once

#include "database_endian.h"
#include "database_result.h"
#include "database_checksum.h"

namespace gxos { namespace db {

const uint32_t kSqlWalHeaderSize = 64;
const uint32_t kSqlWalMaximumPayload = kMaxPageSize + 64;
const uint64_t kSqlWalMaximumBytes = 64ull * 1024 * 1024;

void encodeSqlWalHeader(uint8_t* out, uint32_t pageSize, const uint8_t id[16],
                        uint64_t generation, uint64_t lastTransaction);
DbResult decodeSqlWalHeader(const uint8_t* bytes, uint32_t pageSize,
                            const uint8_t id[16], uint64_t& generation,
                            uint64_t& lastTransaction);

}} // namespace gxos::db
