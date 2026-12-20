#include "database_writable.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace gxos::db;
namespace {
const size_t capacity = 1024 * 1024;
struct File {
    uint8_t live[capacity], durable[capacity];
    size_t size, durableSize;
    bool exists, opened;
};
struct Event { char operation; int file; };
struct Simulation {
    File files[2];
    Event events[4096];
    size_t eventsUsed, allocations, outstanding, failAllocation;
    char failOp; int failFile, failCountdown;
    bool persistFailedSync;
} sim;
unsigned failures;
const uint8_t identity[16] = {1,2,3,4,5,6,0x47,8,0x89,10,11,12,13,14,15,16};
const char* path = "fixture.gxdb";
int code(NativeFileStatus s) { return static_cast<int>(s); }
void event(char op, int file) {
    if (sim.eventsUsed < sizeof(sim.events)/sizeof(sim.events[0]))
        sim.events[sim.eventsUsed++] = {op, file};
}
bool fault(char op, int file) {
    event(op, file);
    return sim.failOp == op && sim.failFile == file && --sim.failCountdown == 0;
}
int indexOf(const char* p) {
    return p && strcmp(p, "fixture.gxdb") == 0 ? 0 :
           p && strcmp(p, "fixture.gxwal") == 0 ? 1 : -1;
}
void reset() {
    for (int i = 0; i < 2; ++i) {
        sim.files[i].size = sim.files[i].durableSize = 0;
        sim.files[i].exists = sim.files[i].opened = false;
    }
    sim.eventsUsed = sim.allocations = sim.outstanding = sim.failAllocation = 0;
    sim.failOp = 0; sim.failFile = -1; sim.failCountdown = 0; sim.persistFailedSync = false;
}
void clearFault() { sim.failOp = 0; sim.failAllocation = 0; }
void inject(char op, int file, int nth, bool persist = false) {
    sim.failOp = op; sim.failFile = file; sim.failCountdown = nth; sim.persistFailedSync = persist;
}
void persist(int i) {
    File& f = sim.files[i]; memcpy(f.durable, f.live, f.size); f.durableSize = f.size;
}
void powerCut() {
    for (int i = 0; i < 2; ++i) {
        File& f = sim.files[i]; memcpy(f.live, f.durable, f.durableSize);
        f.size = f.durableSize; f.opened = false;
    }
    clearFault();
}
int32_t openFile(const char* p, int32_t mode, uint8_t truncate, uint32_t* out) {
    int i = indexOf(p);
    if (i < 0 || !out || fault('O', i)) return code(NativeFileStatus::Io);
    File& f = sim.files[i];
    if (f.opened) return code(NativeFileStatus::Busy);
    if (mode == 2) {
        if (f.exists && !truncate) return code(NativeFileStatus::AlreadyExists);
        f.exists = true; f.size = f.durableSize = 0;
    } else if (!f.exists) return code(NativeFileStatus::NotFound);
    f.opened = true; *out = static_cast<uint32_t>(i + 1); return 0;
}
File* handle(uint32_t h) { return h >= 1 && h <= 2 && sim.files[h-1].opened ? &sim.files[h-1] : nullptr; }
int32_t sizeFile(uint32_t h, uint64_t* n) {
    File* f = handle(h); if (!f || !n || fault('S', h-1)) return code(NativeFileStatus::Io);
    *n = f->size; return 0;
}
int32_t readFile(uint32_t h, uint64_t at, void* p, size_t n) {
    File* f = handle(h); if (!f || fault('R', h-1) || at > f->size || n > f->size - at)
        return code(NativeFileStatus::ShortRead);
    memcpy(p, f->live + static_cast<size_t>(at), n); return 0;
}
int32_t writeFile(uint32_t h, uint64_t at, const void* p, size_t n) {
    File* f = handle(h); if (!f || at > capacity || n > capacity - at) return code(NativeFileStatus::NoSpace);
    bool fail = fault('W', h-1);
    size_t written = fail ? n / 2 : n;
    memcpy(f->live + static_cast<size_t>(at), p, written);
    if (at + written > f->size) f->size = static_cast<size_t>(at + written);
    return fail ? code(NativeFileStatus::ShortWrite) : 0;
}
int32_t truncateFile(uint32_t h, uint64_t n) {
    File* f = handle(h); if (!f || n > capacity || fault('T', h-1)) return code(NativeFileStatus::Io);
    if (n > f->size) memset(f->live + f->size, 0, static_cast<size_t>(n) - f->size);
    f->size = static_cast<size_t>(n); return 0;
}
int32_t flushFile(uint32_t h) {
    if (!handle(h)) return code(NativeFileStatus::Io);
    bool fail = fault('F', h-1);
    if (!fail || sim.persistFailedSync) persist(h-1);
    return fail ? code(NativeFileStatus::Io) : 0;
}
int32_t closeFile(uint32_t h) {
    File* f = handle(h); if (!f) return code(NativeFileStatus::StaleHandle);
    bool fail = fault('C', h-1); f->opened = false;
    return fail ? code(NativeFileStatus::Io) : 0;
}
int32_t existsFile(const char* p, uint8_t* out) {
    int i = indexOf(p); if (i < 0 || !out) return code(NativeFileStatus::InvalidArgument);
    *out = sim.files[i].exists ? 1 : 0; return 0;
}
int32_t removeFile(const char* p) {
    int i = indexOf(p); if (i < 0) return code(NativeFileStatus::InvalidArgument);
    sim.files[i].exists = false; sim.files[i].size = sim.files[i].durableSize = 0; return 0;
}
bool allocate(void*, size_t n, size_t alignment, void** out) {
    ++sim.allocations;
    if (sim.failAllocation == sim.allocations || alignment > alignof(max_align_t)) return false;
    *out = malloc(n); if (!*out) return false;
    ++sim.outstanding; return true;
}
void deallocate(void*, void* p) { if (p) { --sim.outstanding; free(p); } }
NativeDatabaseFileApi api() {
    NativeDatabaseFileApi a = {openFile, sizeFile, readFile, writeFile, truncateFile,
                               flushFile, closeFile, existsFile, removeFile}; return a;
}
GxAllocator allocator() { GxAllocator a = {nullptr, allocate, deallocate, capacity, alignof(max_align_t)}; return a; }
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); ++failures; return false; } } while (0)
WritableColumn columns[2] = {{"id", 3, false}, {"label", 5, true}};
SqlRowField row(uint64_t id) { SqlRowField f = {3, false, id, nullptr, 0}; return f; }
bool insert(WritableDatabase& db, uint64_t id, const char* label) {
    SqlRowField f[2] = {row(id), {5, label == nullptr, 0,
        reinterpret_cast<const uint8_t*>(label), label ? strlen(label) : 0}};
    return db.insert("items", f, 2).isOk();
}
bool verify(WritableDatabase& db, uint64_t count) {
    WritableTable t = {}; CHECK(db.describe("items", t).isOk());
    CHECK(t.id == 1 && t.schemaVersion == 1 && t.columnCount == 2 && t.rowCount == count);
    CHECK(strcmp(t.columns[0].name, "id") == 0 && t.columns[0].type == 3);
    for (uint64_t i = 0; i < count; ++i) {
        SqlRowField f[2] = {}; size_t n = 0;
        CHECK(db.readRow("items", i, f, 2, n).isOk() && n == 2);
        CHECK(f[0].bits == i + 1 && !f[0].isNull);
        if (i == 0) CHECK(!f[1].isNull && f[1].length == 3 && memcmp(f[1].bytes, "one", 3) == 0);
        else CHECK(f[1].isNull);
    }
    SqlRowField f[2] = {}; size_t n = 0;
    CHECK(db.readRow("items", count, f, 2, n).status() == DbStatus::OutOfBounds);
    return true;
}
bool seed() {
    WritableDatabase db(api(), allocator());
    CHECK(db.create(path, 4096, identity, 123).isOk());
    CHECK(db.begin().isOk()); uint32_t id = 0;
    CHECK(db.createTable("items", columns, 2, id).isOk() && id == 1);
    CHECK(insert(db, 1, "one")); CHECK(db.commit().isOk()); CHECK(db.close().isOk());
    return true;
}
bool lifecycle() {
    reset(); CHECK(seed()); CHECK(sim.outstanding == 0);
    WritableDatabase db(api(), allocator()); CHECK(db.open(path).isOk()); CHECK(verify(db, 1));
    CHECK(db.unsupported().status() == DbStatus::UnsupportedOperation);
    CHECK(db.begin().isOk()); CHECK(db.begin().status() == DbStatus::TransactionAlreadyActive);
    CHECK(db.close().status() == DbStatus::TransactionAlreadyActive);
    CHECK(insert(db, 2, nullptr)); CHECK(db.rollback().isOk()); CHECK(verify(db, 1));
    CHECK(db.begin().isOk()); CHECK(insert(db, 2, nullptr));
    sim.eventsUsed = 0; CHECK(db.commit().isOk()); CHECK(db.close().isOk());
    size_t walSync = 4096, dbWrite = 4096, dbSync = 4096, walTruncate = 4096;
    for (size_t i = 0; i < sim.eventsUsed; ++i) {
        Event e = sim.events[i];
        if (e.operation == 'F' && e.file == 1 && walSync == 4096) walSync = i;
        if (e.operation == 'W' && e.file == 0 && dbWrite == 4096) dbWrite = i;
        if (e.operation == 'F' && e.file == 0 && dbSync == 4096) dbSync = i;
        if (e.operation == 'T' && e.file == 1 && walTruncate == 4096) walTruncate = i;
    }
    CHECK(walSync < dbWrite && dbWrite < dbSync && dbSync < walTruncate);
    powerCut(); CHECK(db.open(path).isOk()); CHECK(verify(db, 2)); CHECK(db.close().isOk());
    NativeFilePort port(api()); CHECK(port.open(path, NativeFileOpenMode::ReadWrite, false) == 0);
    uint8_t bytes[2] = {};
    CHECK(!port.readAt(UINT64_MAX, bytes, 2)); CHECK(!port.writeAt(UINT64_MAX, bytes, 2));
    CHECK(port.close() == 0); CHECK(sim.outstanding == 0);
    return true;
}
bool failureCase(char op, int file, int nth, bool persistSync, bool torn, uint64_t expected) {
    reset(); CHECK(seed()); powerCut();
    {
        WritableDatabase db(api(), allocator()); CHECK(db.open(path).isOk()); CHECK(db.begin().isOk());
        CHECK(insert(db, 2, nullptr)); inject(op, file, nth, persistSync);
        CHECK(!db.commit().isOk());
        if (torn) persist(1);
        CHECK(db.close().status() == DbStatus::RecoveryRequired);
    }
    CHECK(sim.outstanding == 0); powerCut();
    {
        WritableDatabase db(api(), allocator()); CHECK(db.open(path).isOk());
        CHECK(verify(db, expected)); CHECK(db.close().isOk());
    }
    CHECK(sim.outstanding == 0); return true;
}
bool failuresAndRecovery() {
    CHECK(failureCase('W', 1, 2, false, true, 1)); // torn PAGE_IMAGE
    CHECK(failureCase('F', 1, 1, false, false, 1)); // WAL barrier lost
    CHECK(failureCase('F', 1, 1, true, false, 2));  // WAL barrier persisted but reported failure
    CHECK(failureCase('W', 0, 1, false, false, 2)); // redo after partial publication
    CHECK(failureCase('F', 0, 1, false, false, 2)); // redo after database sync failure
    reset(); CHECK(seed()); powerCut();
    {
        WritableDatabase db(api(), allocator());
        inject('R', 0, 1); CHECK(!db.open(path).isOk()); clearFault();
        inject('R', 1, 1); CHECK(!db.open(path).isOk()); clearFault();
        inject('O', 1, 1); CHECK(!db.open(path).isOk()); clearFault();
        CHECK(db.open(path).isOk());
        inject('C', 1, 1); CHECK(!db.close().isOk()); clearFault();
    }
    CHECK(!sim.files[0].opened && !sim.files[1].opened && sim.outstanding == 0);
    return true;
}
bool allocationFailures() {
    for (size_t fail = 1; fail <= 50; ++fail) {
        reset(); CHECK(seed()); powerCut();
        bool acknowledged = false;
        {
            WritableDatabase db(api(), allocator()); CHECK(db.open(path).isOk());
            sim.failAllocation = sim.allocations + fail;
            DbResult r = db.begin();
            if (r.isOk()) {
                SqlRowField f[2] = {row(2), {5, true, 0, nullptr, 0}};
                r = db.insert("items", f, 2);
                if (r.isOk()) r = db.commit();
            }
            acknowledged = r.isOk(); clearFault();
            (void)db.rollback(); (void)db.close();
        }
        CHECK(sim.outstanding == 0); powerCut();
        {
            WritableDatabase db(api(), allocator()); CHECK(db.open(path).isOk());
            WritableTable t = {}; CHECK(db.describe("items", t).isOk());
            CHECK(t.rowCount == 1 || t.rowCount == 2);
            CHECK(!acknowledged || t.rowCount == 2);
            CHECK(verify(db, t.rowCount)); CHECK(db.close().isOk());
        }
        CHECK(sim.outstanding == 0);
    }
    return true;
}
bool recoveryFailures() {
    reset(); CHECK(seed()); powerCut();
    {
        WritableDatabase db(api(), allocator()); CHECK(db.open(path).isOk());
        CHECK(db.begin().isOk()); CHECK(insert(db, 2, nullptr));
        inject('W', 0, 1); CHECK(!db.commit().isOk());
        CHECK(db.close().status() == DbStatus::RecoveryRequired);
    }
    powerCut();
    const size_t walBytes = sim.files[1].durableSize;
    CHECK(walBytes > 64);
    {
        WritableDatabase db(api(), allocator());
        inject('R', 1, 2); CHECK(!db.open(path).isOk()); clearFault();
        CHECK(sim.files[1].durableSize == walBytes);
        inject('F', 0, 1); CHECK(!db.open(path).isOk()); clearFault();
        CHECK(sim.files[1].durableSize == walBytes);
    }
    powerCut();
    {
        // A damaged complete record must be rejected without checkpointing.
        sim.files[1].live[64 + 16] ^= 1;
        WritableDatabase db(api(), allocator());
        CHECK(db.open(path).status() == DbStatus::WalCorrupt);
        CHECK(sim.files[1].durableSize == walBytes);
    }
    powerCut();
    {
        WritableDatabase db(api(), allocator()); CHECK(db.open(path).isOk());
        CHECK(verify(db, 2)); CHECK(db.close().isOk());
    }
    CHECK(sim.outstanding == 0);
    return true;
}
bool createFailures() {
    const char operations[] = {'O','W','F'};
    for (size_t i = 0; i < sizeof(operations); ++i) {
        for (int file = 0; file < 2; ++file) {
            reset(); inject(operations[i], file, 1);
            {
                WritableDatabase db(api(), allocator());
                CHECK(!db.create(path, 4096, identity, 123).isOk());
            }
            CHECK(!sim.files[0].exists && !sim.files[1].exists);
            CHECK(!sim.files[0].opened && !sim.files[1].opened && sim.outstanding == 0);
        }
    }
    reset();
    {
        WritableDatabase db(api(), allocator()); CHECK(db.create(path, 512, identity, 123).isOk());
        CHECK(db.begin().isOk()); uint32_t id = 0;
        CHECK(db.createTable("items", columns, 2, id).isOk()); CHECK(db.commit().isOk());
        WritableTable t = {}; CHECK(db.describe("items", t).isOk() && t.rowCount == 0);
        SqlRowField f[2] = {}; size_t n = 0;
        CHECK(db.readRow("items", 0, f, 2, n).status() == DbStatus::OutOfBounds);
        CHECK(db.begin().isOk());
        uint8_t label[200]; memset(label, 'x', sizeof(label));
        for (uint64_t i = 0; i < 10; ++i) {
            SqlRowField rowFields[2] = {row(i), {5,false,0,label,sizeof(label)}};
            CHECK(db.insert("items", rowFields, 2).isOk());
        }
        CHECK(db.commit().isOk()); CHECK(db.close().isOk());
    }
    powerCut();
    {
        WritableDatabase db(api(), allocator()); CHECK(db.open(path).isOk());
        WritableTable t = {}; CHECK(db.describe("items", t).isOk() && t.pageCount > 1 && t.rowCount == 10);
        for (uint64_t i = 0; i < 10; ++i) {
            SqlRowField f[2] = {}; size_t n = 0;
            CHECK(db.readRow("items", i, f, 2, n).isOk() && f[0].bits == i &&
                  f[1].length == 200 && f[1].bytes[199] == 'x');
        }
        CHECK(db.close().isOk());
    }
    CHECK(sim.outstanding == 0);
    return true;
}
bool allocationDuringOpen() {
    for (size_t fail = 1; fail <= 24; ++fail) {
        reset(); CHECK(seed()); powerCut();
        {
            WritableDatabase db(api(), allocator()); CHECK(db.open(path).isOk());
            CHECK(db.begin().isOk()); CHECK(insert(db, 2, nullptr));
            inject('W', 0, 1); CHECK(!db.commit().isOk());
            CHECK(db.close().status() == DbStatus::RecoveryRequired);
        }
        powerCut();
        const size_t walBytes = sim.files[1].durableSize;
        sim.failAllocation = sim.allocations + fail;
        {
            WritableDatabase db(api(), allocator());
            DbResult r = db.open(path);
            if (r.isOk()) CHECK(db.close().isOk());
            else CHECK(sim.files[1].durableSize == walBytes);
        }
        clearFault(); CHECK(sim.outstanding == 0); powerCut();
        {
            WritableDatabase db(api(), allocator()); CHECK(db.open(path).isOk());
            CHECK(verify(db, 2)); CHECK(db.close().isOk());
        }
        CHECK(sim.outstanding == 0);
    }
    return true;
}
}
int main() {
    bool ok = lifecycle() && failuresAndRecovery() && allocationFailures() &&
              recoveryFailures() && createFailures() && allocationDuringOpen();
    printf("SQL writable strict harness: %s (%u failures)\n", ok ? "PASS" : "FAIL", failures);
    return ok ? 0 : 1;
}
