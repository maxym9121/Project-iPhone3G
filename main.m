#import <UIKit/UIKit.h>
#import "latency.h"
#import "Panel.h"
@interface Lab : NSObject <UIApplicationDelegate> {
    UIWindow *window; UINavigationController *nav;
}
@end
@implementation Lab
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options {
    window = [[UIWindow alloc] initWithFrame:[[UIScreen mainScreen] bounds]];
    Panel *panel=[[[Panel alloc] initWithStyle:UITableViewStylePlain] autorelease];
    nav=[[UINavigationController alloc] initWithRootViewController:panel];
    window.rootViewController=nav;
    [window makeKeyAndVisible];
    [[[[Pulse alloc] init] autorelease] start]; return YES;
}
- (void)dealloc { [nav release]; [window release]; [super dealloc]; }
@end
int main(int argc, char **argv) {
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    int result = UIApplicationMain(argc, argv, nil, @"Lab");
    [pool drain];
    return result;
}



