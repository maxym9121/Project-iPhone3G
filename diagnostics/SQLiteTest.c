#include "legacy.h"
int diagnose(void) {
    sqlite3 *db=0;
    int bad=sqlite3_open(":memory:",&db);
    if (!bad) bad=sqlite3_exec(db,"CREATE TABLE test(n INTEGER);",0,0,0);
    return !db || sqlite3_close(db) || bad;
}
