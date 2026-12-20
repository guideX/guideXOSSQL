#include "database_relational.h"
#include "database_heap.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif
using namespace gxos::db;
int main(int argc, char** argv) {
    if (argc != 4) return 2;
    const char* op = argv[1]; const char* path = argv[2]; uint64_t n = strtoull(argv[3], nullptr, 10);
    std::unique_ptr<Database> db;
    if (!strcmp(op,"create")) {
        DatabaseCreateOptions o; o.generateDatabaseId = false; o.creationTimeUnixNanos = 123;
        const uint8_t id[16] = {1,2,3,4,5,6,0x47,8,0x89,10,11,12,13,14,15,16};
        memcpy(o.databaseId,id,16);
        if (!Database::create(path,o,db).isOk()) return 1;
        TableDefinition t("items"); t.columns.push_back(ColumnDefinition("id",DbType::Int64,false));
        t.columns.push_back(ColumnDefinition("label",DbType::Text,false)); uint32_t idOut = 0;
        if (!db->createTable(t,idOut).isOk()) return 1;
    } else if (!Database::open(path,DatabaseOpenOptions(),db).isOk()) return 1;
    std::unique_ptr<Table> table;
    if (!db->openTable("items",table).isOk()) return 1;
    if (!strcmp(op,"create") || !strcmp(op,"append") || !strcmp(op,"append-crash")) {
        uint64_t value = !strcmp(op,"create") ? 1 : n;
        if (!table->insert({DbValue::int64(static_cast<int64_t>(value)),DbValue::text("v")}).isOk()) return 1;
    } else if (!strcmp(op,"verify")) {
        if (table->rowCount() != n) return 1;
        std::unique_ptr<TableScan> scan;
        if (!table->scanStart(scan).isOk()) return 1;
        std::vector<DbValue> row;
        for (uint64_t i = 1; i <= n; ++i)
            if (!scan->next(row) || row.size() != 2 || row[0].int64Value() != static_cast<int64_t>(i) ||
                row[1].textValue() != "v") return 1;
        if (scan->next(row) || !scan->status().isOk()) return 1;
    }
    if (!strcmp(op,"append-crash")) { fflush(stdout); _exit(0); }
    table.reset(); return db->close().isOk() ? 0 : 1;
}
