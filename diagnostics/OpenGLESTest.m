#include "legacy.h"
int diagnose(void) {
    NSAutoreleasePool *pool=[[NSAutoreleasePool alloc] init];
    EAGLContext *ctx=[[EAGLContext alloc] initWithAPI:1];
    int ok=ctx && [EAGLContext setCurrentContext:ctx] && glGetString(0x1f02) && !glGetError();
    [EAGLContext setCurrentContext:(id)0];
    [ctx release];
    [pool drain];
    return !ok;
}
