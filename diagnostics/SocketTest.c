#include "legacy.h"
int diagnose(void) {
    int fd=socket(2,1,0); /* Darwin AF_INET, SOCK_STREAM. No connection. */
    return fd<0 || close(fd);
}
