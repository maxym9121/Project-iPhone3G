#include "legacy.h"
@interface TestDelegate : NSObject
@end
@implementation TestDelegate
- (void)applicationDidFinishLaunching:(id)sender {
    int ok=sender && sender==[UIApplication sharedApplication];
    puts(ok ? "UIKitTest PASS" : "UIKitTest FAIL");
    exit(!ok);
}
@end
int main(int argc,char **argv) {
    puts("UIKitTest START");
    NSAutoreleasePool *pool=[[NSAutoreleasePool alloc] init];
    UIApplicationMain(argc,argv,(id)0,[NSString stringWithUTF8String:"TestDelegate"]);
    [pool drain];
    puts("UIKitTest FAIL");
    return 1;
}
