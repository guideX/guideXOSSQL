#pragma once
#include "database_writable.h"

namespace gxos { namespace db {
bool writableName(const char* name, size_t& length);
bool writableNamesEqual(const char* a, const char* b);
DbResult encodeWritableCatalog(const WritableCatalog& catalog, uint32_t pageSize,
                               GxArray& output);
DbResult decodeWritableCatalog(const uint8_t* data, size_t size, uint64_t pageCount,
                               WritableCatalog& output);
}} // namespace gxos::db
