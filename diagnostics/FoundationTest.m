#include "legacy.h"
int diagnose(void) {
    NSAutoreleasePool *pool=[[NSAutoreleasePool alloc] init];
    NSString *s=[NSString stringWithUTF8String:"abc"];
    int ok=[s length]==3;
    [pool drain];
    return !ok;
}
