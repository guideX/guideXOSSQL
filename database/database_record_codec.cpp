#include "database_record_codec.h"

namespace gxos { namespace db {

DbResult encodeSqlRow(const SqlRowField* fields, size_t count, uint8_t* out,
                      size_t capacity, size_t& length) {
    if ((!fields && count) || count > kMaxColumnsPerTable)
        return DbResult::error(DbStatus::InvalidArgument, "invalid row field count");
    size_t fixed = 0, variable = 0, variableCount = 0;
    for (size_t i = 0; i < count; ++i) {
        const SqlRowField& f = fields[i];
        if (f.type < 1 || f.type > 6)
            return DbResult::error(DbStatus::InvalidArgument, "invalid row field type");
        if (f.isNull) continue;
        if (f.type <= 4) {
            const size_t widths[] = {0, 1, 4, 8, 8};
            fixed += widths[f.type];
        } else {
            if (f.length > kMaxRowBytes || (f.length && !f.bytes))
                return DbResult::error(DbStatus::InvalidArgument, "invalid variable field");
            variable += f.length;
            ++variableCount;
        }
    }
    const size_t bitmap = (count + 7) / 8;
    const size_t total = 8 + bitmap + fixed + 4 * variableCount + variable;
    if (total > kMaxRowBytes || (out && capacity < total))
        return DbResult::error(DbStatus::InvalidArgument, "row exceeds capacity");
    length = total;
    if (!out) return DbResult::ok();
    for (size_t i = 0; i < total; ++i) out[i] = 0;
    storeLe32(out, static_cast<uint32_t>(total));
    storeLe16(out + 4, static_cast<uint16_t>(count));
    size_t a = 8 + bitmap, lengths = a + fixed, data = lengths + 4 * variableCount;
    for (size_t i = 0; i < count; ++i) {
        const SqlRowField& f = fields[i];
        if (f.isNull) { out[8 + i / 8] |= static_cast<uint8_t>(1u << (i % 8)); continue; }
        switch (f.type) {
        case 1: out[a++] = f.bits ? 1 : 0; break;
        case 2: storeLe32(out + a, static_cast<uint32_t>(f.bits)); a += 4; break;
        case 3: case 4: storeLe64(out + a, f.bits); a += 8; break;
        default:
            storeLe32(out + lengths, static_cast<uint32_t>(f.length)); lengths += 4;
            for (size_t j = 0; j < f.length; ++j) out[data++] = f.bytes[j];
            break;
        }
    }
    return DbResult::ok();
}

}} // namespace gxos::db
