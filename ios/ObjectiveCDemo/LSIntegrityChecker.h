#import <Foundation/Foundation.h>
#import <CoreLocation/CoreLocation.h>

NS_ASSUME_NONNULL_BEGIN

/// 设备完整性位掩码（与 C++ AttendanceIntegrityFlag / ls_attendance_integrity_flag 一致）。
typedef NS_OPTIONS(int, LSIntegrityFlag) {
    LSIntegrityFlagOk = 0,
    LSIntegrityFlagMockLocation = 1 << 0,
    LSIntegrityFlagDeveloperOptions = 1 << 1,
    LSIntegrityFlagUSBDebugging = 1 << 2,
    LSIntegrityFlagEmulator = 1 << 3,
    LSIntegrityFlagRootedOrJailbroken = 1 << 4,
    LSIntegrityFlagVirtualLocationApp = 1 << 5
};

@interface LSIntegrityResult : NSObject
@property (nonatomic, assign, readonly) int flags;
@property (nonatomic, assign, readonly) double trust;
@property (nonatomic, copy, readonly) NSString *label;
- (instancetype)initWithFlags:(int)flags trust:(double)trust label:(NSString *)label NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
@end

/// iOS 端设备完整性检测：模拟定位/外接定位源（iOS 15+ sourceInformation）、越狱路径检测。
/// 测试钩子：环境变量 `ATTENDANCE_FORCE_INTEGRITY_FLAGS` 可强制注入位掩码。
@interface LSIntegrityChecker : NSObject
+ (LSIntegrityResult *)evaluateLocation:(nullable CLLocation *)location;
+ (NSString *)nameForFlags:(int)flags;
@end

NS_ASSUME_NONNULL_END
