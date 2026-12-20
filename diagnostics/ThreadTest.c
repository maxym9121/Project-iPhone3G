#include "legacy.h"
static void *worker(void *arg) { *(int *)arg=42; return arg; }
int diagnose(void) {
    static int value;
    pthread_t t;
    void *result=0;
    if (pthread_create(&t,0,worker,&value)) return 1;
    return pthread_join(t,&result) || result!=&value || value!=42;
}
