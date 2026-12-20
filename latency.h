// NSTimer on the main run loop. Report scheduling gaps, including scrolling.
@interface Pulse : NSObject { double last, worst; int samples; }
- (void)start;
@end
@implementation Pulse
- (void)start {
    last=[NSDate timeIntervalSinceReferenceDate];
    [NSTimer scheduledTimerWithTimeInterval:0.02 target:self selector:@selector(tick:) userInfo:nil repeats:YES];
}
- (void)tick:(NSTimer *)timer {
    double t=[NSDate timeIntervalSinceReferenceDate], delta=t-last;
    last=t;
    if(delta>worst) worst=delta;
    if(++samples==250){
        [timer invalidate];
        NSString *file=[NSHomeDirectory() stringByAppendingPathComponent:@"Documents/ui.csv"];
        NSString *csv=[NSString stringWithFormat:@"samples,max_gap_ms\n%d,%.3f\n",samples,1000*worst];
        NSError *err=nil;
        if(![csv writeToFile:file atomically:YES encoding:NSUTF8StringEncoding error:&err]) NSLog(@"%@",err);
        NSLog(@"%@",csv);
    }
}
@end
