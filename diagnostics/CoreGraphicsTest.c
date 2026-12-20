#include "legacy.h"
int diagnose(void) {
    CGColorSpaceRef space=CGColorSpaceCreateDeviceRGB();
    if (!space) return 1;
    int bad=CGColorSpaceGetNumberOfComponents(space)!=3;
    CGColorSpaceRelease(space);
    return bad;
}
