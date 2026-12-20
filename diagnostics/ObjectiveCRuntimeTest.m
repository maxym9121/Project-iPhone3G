#include "legacy.h"
int diagnose(void) {
    Class c=objc_getClass("NSObject");
    SEL s=sel_registerName("init");
    return !(c && class_getName(c)[0]=='N' && s && sel_getName(s)[0]=='i');
}
