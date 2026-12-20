#include "database_writable.h"
#include "sql_writable_host_files.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif
using namespace gxos::db;
namespace {
bool allocate(void*, size_t n, size_t alignment, void** p) {
    if (alignment > alignof(max_align_t)) return false;
    *p = malloc(n); return *p != nullptr;
}
void release(void*, void* p) { free(p); }
GxAllocator allocator() { GxAllocator a = {nullptr, allocate, release, SIZE_MAX, alignof(max_align_t)}; return a; }
const uint8_t id[16] = {1,2,3,4,5,6,0x47,8,0x89,10,11,12,13,14,15,16};
bool append(WritableDatabase& db, uint64_t n) {
    const uint8_t label[] = {'v'};
    SqlRowField fields[2] = {{3,false,n,nullptr,0}, {5,false,0,label,1}};
    return db.begin().isOk() && db.insert("items", fields, 2).isOk() && db.commit().isOk();
}
bool verify(WritableDatabase& db, uint64_t n) {
    WritableTable t = {};
    if (!db.describe("items", t).isOk() || t.rowCount != n || t.columnCount != 2 ||
        strcmp(t.columns[0].name, "id") || strcmp(t.columns[1].name, "label")) return false;
    for (uint64_t i = 0; i < n; ++i) {
        SqlRowField f[2] = {}; size_t count = 0;
        if (!db.readRow("items", i, f, 2, count).isOk() || count != 2 ||
            f[0].bits != i + 1 || f[1].isNull || f[1].length != 1 || f[1].bytes[0] != 'v') return false;
    }
    return true;
}
}
int main(int argc, char** argv) {
    if (argc != 4) return 2;
    const char* op = argv[1]; const char* path = argv[2]; uint64_t n = strtoull(argv[3], nullptr, 10);
    WritableDatabase db(sql_test_host::api(), allocator());
    if (!strcmp(op, "create")) {
        WritableColumn columns[2] = {{"id",3,false},{"label",5,false}};
        uint32_t table = 0;
        if (!db.create(path,4096,id,123).isOk() || !db.begin().isOk() ||
            !db.createTable("items",columns,2,table).isOk() || !db.commit().isOk() ||
            !append(db,1)) return 1;
    } else {
        if (!db.open(path).isOk()) return 1;
        if ((!strcmp(op,"append") || !strcmp(op,"append-crash")) && !append(db,n)) return 1;
        if (!strcmp(op,"verify") && !verify(db,n)) return 1;
    }
    if (!strcmp(op,"append-crash")) { fflush(stdout); _exit(0); }
    return db.close().isOk() ? 0 : 1;
}
