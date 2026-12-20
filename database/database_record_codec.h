#pragma once

#include "database_endian.h"
#include "database_result.h"

namespace gxos { namespace db {

// SQL2 catalog record prefixes, shared by hosted and provider-only writers.
inline void encodeTablePrefix(uint8_t* p, uint32_t id, uint32_t version,
                              uint32_t columns, uint64_t first, uint32_t pages,
                              uint64_t rows, uint32_t nameLength) {
    storeLe32(p, id);
    storeLe32(p + 4, version);
    storeLe32(p + 8, columns);
    storeLe64(p + 12, first);
    storeLe32(p + 20, pages);
    storeLe64(p + 24, rows);
    storeLe32(p + 32, 0);
    storeLe32(p + 36, nameLength);
}

inline void encodeColumnPrefix(uint8_t* p, uint32_t ordinal, uint16_t type,
                               bool nullable, uint32_t nameLength) {
    storeLe32(p, ordinal);
    storeLe16(p + 4, type);
    storeLe16(p + 6, nullable ? 1u : 0u);
    storeLe32(p + 8, 0);
    storeLe32(p + 12, nameLength);
}

// Values use the persisted SQL2 type ids. Fixed values carry their bit
// representation. Text and blob bytes are borrowed for the duration of encoding.
struct SqlRowField {
    uint16_t type;
    bool isNull;
    uint64_t bits;
    const uint8_t* bytes;
    size_t length;
};

// A null output measures the row. A non-null output must have sufficient
// capacity. Validation completes before the destination is modified.
DbResult encodeSqlRow(const SqlRowField* fields, size_t count, uint8_t* output,
                      size_t capacity, size_t& length);

}} // namespace gxos::db
