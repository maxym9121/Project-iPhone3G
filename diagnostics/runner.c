#include "legacy.h"
int diagnose(void);
int main(void) {
    puts(TEST_NAME " START");
    int rc = diagnose();
    puts(rc ? TEST_NAME " FAIL" : TEST_NAME " PASS");
    return rc;
}
