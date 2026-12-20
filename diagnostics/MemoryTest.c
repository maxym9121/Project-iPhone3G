#include "legacy.h"
int diagnose(void) {
    volatile unsigned char *p=malloc(4096);
    if (!p) return 1;
    for (unsigned i=0;i<4096;i++) p[i]=(unsigned char)i;
    int bad=p[4095]!=255 || p[0]!=0;
    free((void *)p);
    return bad;
}
