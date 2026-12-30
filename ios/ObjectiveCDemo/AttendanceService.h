#import <Foundation/Foundation.h>
#import <CoreLocation/CoreLocation.h>

NS_ASSUME_NONNULL_BEGIN

/// 考勤配置（对应 C++ AttendanceConfig / Swift AttendanceConfig）。
@interface LSAttendanceConfig : NSObject
@property (nonatomic, copy) NSString *officeName;
@property (nonatomic, assign) CLLocationCoordinate2D office;
@property (nonatomic, assign) double radiusMeters;

- (instancetype)initWithOffice:(CLLocationCoordinate2D)office
                   radiusMeters:(double)radiusMeters
                     officeName:(NSString *)officeName NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
@end

/// 一次打卡请求（对应 C++ AttendancePunch / Swift AttendancePunch）。
@interface LSAttendancePunch : NSObject
@property (nonatomic, copy) NSString *userId;
@property (nonatomic, assign) CLLocationCoordinate2D position;
@property (nonatomic, assign) NSTimeInterval timestamp;
@property (nonatomic, copy) NSString *timestampText;
@property (nonatomic, assign) double accuracyMeters;
@property (nonatomic, copy) NSString *addressText;

- (instancetype)initWithUserId:(NSString *)userId
                      position:(CLLocationCoordinate2D)position
                     timestamp:(NSTimeInterval)timestamp
                 timestampText:(NSString *)timestampText
                accuracyMeters:(double)accuracyMeters
                   addressText:(NSString *)addressText NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
@end

/// 打卡结果（对应 C++ AttendanceResult / Swift AttendanceResult）。
@interface LSAttendanceResult : NSObject
@property (nonatomic, assign, readonly) BOOL success;
@property (nonatomic, copy, readonly) NSString *status;
@property (nonatomic, copy, readonly) NSString *reason;
@property (nonatomic, copy, readonly) NSString *userId;
@property (nonatomic, copy, readonly) NSString *timestamp;
@property (nonatomic, copy, readonly) NSString *address;
@property (nonatomic, copy, readonly) NSString *officeName;
@property (nonatomic, assign, readonly) double distanceMeters;
@property (nonatomic, assign, readonly) double radiusMeters;
@property (nonatomic, assign, readonly) double accuracyMeters;
@property (nonatomic, assign, readonly) CLLocationCoordinate2D position;
@property (nonatomic, copy, readonly) NSString *plainText;
@end

/// Objective-C 封装的考勤服务：只负责把请求转给 C API `ls_attendance_check_in`，
/// 定位算法、围栏判定与纯文本格式全部复用 C++ core。
@interface LSAttendanceService : NSObject
@property (nonatomic, strong, readonly) LSAttendanceConfig *config;

- (instancetype)initWithConfig:(LSAttendanceConfig *)config NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
- (nullable LSAttendanceResult *)checkIn:(LSAttendancePunch *)punch;
@end

NS_ASSUME_NONNULL_END