/* Independent declarations for the small subset used here, no SDK headers. */
typedef struct { float x, y, width, height; } Frame;
@interface NSObject
+ (id)alloc;
- (id)init;
- (void)release;
@end
@interface NSAutoreleasePool : NSObject
- (void)drain;
@end
@interface NSString : NSObject
+ (id)stringWithUTF8String:(const char *)bytes;
@end
@interface UIColor : NSObject
+ (id)whiteColor;
+ (id)blackColor;
@end
@interface UIView : NSObject
- (id)initWithFrame:(Frame)rect;
- (void)addSubview:(UIView *)view;
- (void)setBackgroundColor:(UIColor *)color;
@end
@interface UIWindow : UIView
- (void)makeKeyAndVisible;
@end
@interface UILabel : UIView
- (void)setText:(NSString *)text;
- (void)setTextColor:(UIColor *)color;
- (void)setTextAlignment:(int)alignment;
@end
extern int UIApplicationMain(int, char **, NSString *, NSString *);

static UIWindow *window;
@interface MiniDelegate : NSObject
@end
@implementation MiniDelegate
- (void)applicationDidFinishLaunching:(id)application {
    (void)application;
    Frame screen = {0, 0, 320, 480};
    window = [[UIWindow alloc] initWithFrame:screen];
    UILabel *label = [[UILabel alloc] initWithFrame:screen];
    [label setText:[NSString stringWithUTF8String:"Hello, iPhone 3G!"]];
    [label setTextAlignment:1];
    [label setTextColor:[UIColor whiteColor]];
    [label setBackgroundColor:[UIColor blackColor]];
    [window addSubview:label];
    [label release];
    [window makeKeyAndVisible];
}
@end

int main(int argc, char **argv) {
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    int result = UIApplicationMain(argc, argv, (id)0, [NSString stringWithUTF8String:"MiniDelegate"]);
    [pool drain];
    return result;
}
