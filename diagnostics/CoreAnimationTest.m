#include "legacy.h"
int diagnose(void) {
    NSAutoreleasePool *pool=[[NSAutoreleasePool alloc] init];
    CALayer *layer=[CALayer layer];
    [layer setOpacity:0.5f];
    int ok=[layer opacity]==0.5f;
    [pool drain];
    return !ok;
}
