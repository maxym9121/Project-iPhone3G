#include "legacy.h"
int diagnose(void) {
    FILE *f=tmpfile();
    if (!f) return 1;
    int bad=fputc(42,f)!=42 || fseek(f,0,0) || fgetc(f)!=42;
    return fclose(f)!=0 || bad;
}
