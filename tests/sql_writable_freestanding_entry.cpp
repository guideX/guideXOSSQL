// No operating system or hosted C++ runtime is used by this qualification
// entry. The two simulated files have separate live and durable byte images.
#include "database_writable.h"

extern "C" void* memcpy(void* dst, const void* src, size_t n) {
    uint8_t* d = static_cast<uint8_t*>(dst);
    const uint8_t* s = static_cast<const uint8_t*>(src);
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}
extern "C" void* memset(void* dst, int value, size_t n) {
    uint8_t* d = static_cast<uint8_t*>(dst);
    for (size_t i = 0; i < n; ++i) d[i] = static_cast<uint8_t>(value);
    return dst;
}
extern "C" int memcmp(const void* a, const void* b, size_t n) {
    const uint8_t* x = static_cast<const uint8_t*>(a);
    const uint8_t* y = static_cast<const uint8_t*>(b);
    for (size_t i = 0; i < n; ++i) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    return 0;
}

using namespace gxos::db;
namespace {
const size_t fileCapacity = 65536;
struct File { uint8_t live[fileCapacity], durable[fileCapacity]; size_t size, saved; bool exists, open; };
File files[2];
alignas(16) uint8_t blocks[96][8192];
bool used[96];
bool failDatabaseWrite;
bool allocate(void*, size_t n, size_t alignment, void** out) {
    if (n > sizeof(blocks[0]) || alignment > 16) return false;
    for (size_t i = 0; i < 96; ++i) if (!used[i]) {
        used[i] = true; *out = blocks[i]; return true;
    }
    return false;
}
void deallocate(void*, void* p) {
    for (size_t i = 0; i < 96; ++i) if (p == blocks[i]) { used[i] = false; return; }
}
bool equal(const char* a, const char* b) {
    size_t i = 0; while (a[i] && a[i] == b[i]) ++i; return a[i] == b[i];
}
int pathIndex(const char* p) {
    if (!p) return -1;
    return equal(p, "test.gxdb") ? 0 : equal(p, "test.gxwal") ? 1 : -1;
}
int32_t openFile(const char* p, int32_t mode, uint8_t truncate, uint32_t* h) {
    int i = pathIndex(p); if (i < 0 || !h) return 16;
    File& f = files[i]; if (f.open) return 11;
    if (mode == 2) {
        if (f.exists && !truncate) return 2;
        f.exists = true; f.size = f.saved = 0;
    } else if (!f.exists) return 1;
    f.open = true; *h = static_cast<uint32_t>(i + 1); return 0;
}
File* file(uint32_t h) { return h >= 1 && h <= 2 && files[h-1].open ? &files[h-1] : nullptr; }
int32_t sizeFile(uint32_t h, uint64_t* n) {
    File* f = file(h); if (!f || !n) return 16; *n = f->size; return 0;
}
int32_t readFile(uint32_t h, uint64_t at, void* p, size_t n) {
    File* f = file(h); if (!f || at > f->size || n > f->size - at) return 13;
    memcpy(p, f->live + static_cast<size_t>(at), n); return 0;
}
int32_t writeFile(uint32_t h, uint64_t at, const void* p, size_t n) {
    File* f = file(h); if (!f || (h == 1 && failDatabaseWrite) ||
        at > fileCapacity || n > fileCapacity - at) return 14;
    memcpy(f->live + static_cast<size_t>(at), p, n);
    if (at + n > f->size) f->size = static_cast<size_t>(at + n);
    return 0;
}
int32_t truncateFile(uint32_t h, uint64_t n) {
    File* f = file(h); if (!f || n > fileCapacity) return 16;
    if (n > f->size) memset(f->live + f->size, 0, static_cast<size_t>(n) - f->size);
    f->size = static_cast<size_t>(n); return 0;
}
int32_t flushFile(uint32_t h) {
    File* f = file(h); if (!f) return 16;
    memcpy(f->durable, f->live, f->size); f->saved = f->size; return 0;
}
int32_t closeFile(uint32_t h) { File* f = file(h); if (!f) return 5; f->open = false; return 0; }
int32_t existsFile(const char* p, uint8_t* out) {
    int i = pathIndex(p); if (i < 0 || !out) return 16; *out = files[i].exists; return 0;
}
int32_t removeFile(const char* p) {
    int i = pathIndex(p); if (i < 0) return 16;
    files[i].exists = false; files[i].size = files[i].saved = 0; return 0;
}
void powerCut() {
    for (size_t i = 0; i < 2; ++i) {
        memcpy(files[i].live, files[i].durable, files[i].saved);
        files[i].size = files[i].saved; files[i].open = false;
    }
    failDatabaseWrite = false;
}
}
extern "C" int gx_sql_freestanding_entry() {
    NativeDatabaseFileApi api = {openFile,sizeFile,readFile,writeFile,truncateFile,
                                 flushFile,closeFile,existsFile,removeFile};
    GxAllocator allocator = {nullptr,allocate,deallocate,sizeof(blocks[0]),16};
    const uint8_t id[16] = {1,2,3,4,5,6,0x47,8,0x89,10,11,12,13,14,15,16};
    WritableDatabase db(api, allocator);
    if (!db.create("test.gxdb",512,id,123).isOk() || !db.begin().isOk()) return 1;
    WritableColumn columns[1] = {{"id",3,false}};
    uint32_t table = 0; SqlRowField field = {3,false,1,nullptr,0};
    if (!db.createTable("items",columns,1,table).isOk() ||
        !db.insert("items",&field,1).isOk() || !db.commit().isOk() || !db.close().isOk()) return 2;
    powerCut();
    if (!db.open("test.gxdb").isOk() || !db.begin().isOk()) return 3;
    field.bits = 2;
    if (!db.insert("items",&field,1).isOk()) return 4;
    failDatabaseWrite = true;
    if (db.commit().isOk() || db.close().status() != DbStatus::RecoveryRequired) return 5;
    powerCut();
    if (!db.open("test.gxdb").isOk()) return 6;
    SqlRowField out = {}; size_t count = 0;
    if (!db.readRow("items",1,&out,1,count).isOk() || count != 1 || out.bits != 2) return 7;
    if (!db.close().isOk()) return 8;
    for (size_t i = 0; i < 96; ++i) if (used[i]) return 9;
    return 0;
}
