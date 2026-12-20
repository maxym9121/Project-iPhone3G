#import <UIKit/UIKit.h>
#import "latency.h"
@interface Lab : NSObject <UIApplicationDelegate> {
    UIWindow *window;
}
@end
@implementation Lab
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options {
    window = [[UIWindow alloc] initWithFrame:[[UIScreen mainScreen] bounds]];
    UILabel *label = [[[UILabel alloc] initWithFrame:window.bounds] autorelease];
    label.backgroundColor = [UIColor blackColor];
    label.textColor = [UIColor whiteColor];
    label.textAlignment = UITextAlignmentCenter;
    label.text = @"Привет, iPhone 3G!";
    [window addSubview:label];
    [window makeKeyAndVisible];
    [[[[Pulse alloc] init] autorelease] start]; return YES;
}
- (void)dealloc { [window release]; [super dealloc]; }
@end
int main(int argc, char **argv) {
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    int result = UIApplicationMain(argc, argv, nil, @"Lab");
    [pool drain];
    return result;
}

