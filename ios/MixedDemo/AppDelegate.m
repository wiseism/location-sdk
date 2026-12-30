#import "AppDelegate.h"
// Swift 编译器根据 Swift 源码生成的头文件（Xcode 中名为 MixedDemo-Swift.h）。
// 这里演示 Objective-C -> Swift 方向：OC 直接调用 Swift 的 @objc 类。
#import "MixedDemo-Swift.h"

@implementation AppDelegate

- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)launchOptions {
    // 1) Objective-C 调用 Swift 的 MixedAttendanceFormatter。
    MixedAttendanceFormatter *formatter = [[MixedAttendanceFormatter alloc] init];
    formatter.prefix = @"OC调用Swift";
    NSLog(@"%@", [formatter summaryWithStatus:@"SUCCESS" distanceMeters:10.0]);

    // 2) Objective-C 调用 Swift 的 MixedAttendanceBridge，拿到承载 SwiftUI 页面的 controller。
    //    该 SwiftUI 页面内部会调用 Objective-C 的 LXMObjCAttendanceService（Swift -> OC）。
    MixedAttendanceBridge *bridge = [[MixedAttendanceBridge alloc] init];
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [bridge makeRootViewController];
    [self.window makeKeyAndVisible];
    return YES;
}

@end