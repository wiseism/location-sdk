#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// 混编示例：Objective-C 考勤配置类（Swift 通过 Bridging Header 使用）。
@interface LXMObjCAttendanceConfig : NSObject
@property (nonatomic, copy, readonly) NSString *officeName;
@property (nonatomic, assign, readonly) double officeLatitude;
@property (nonatomic, assign, readonly) double officeLongitude;
@property (nonatomic, assign, readonly) double radiusMeters;

- (instancetype)initWithOfficeLatitude:(double)officeLatitude
                             longitude:(double)officeLongitude
                          radiusMeters:(double)radiusMeters
                            officeName:(NSString *)officeName NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
@end

/// 混编示例：Objective-C 打卡请求类。
@interface LXMObjCAttendancePunch : NSObject
@property (nonatomic, copy, readonly) NSString *userId;
@property (nonatomic, assign, readonly) double latitude;
@property (nonatomic, assign, readonly) double longitude;
@property (nonatomic, assign, readonly) NSTimeInterval timestamp;
@property (nonatomic, copy, readonly) NSString *timestampText;
@property (nonatomic, assign, readonly) double accuracyMeters;
@property (nonatomic, copy, readonly) NSString *addressText;
@property (nonatomic, assign, readonly) int integrityFlags;
@property (nonatomic, assign, readonly) double trust;

- (instancetype)initWithUserId:(NSString *)userId
                      latitude:(double)latitude
                     longitude:(double)longitude
                     timestamp:(NSTimeInterval)timestamp
                 timestampText:(NSString *)timestampText
                accuracyMeters:(double)accuracyMeters
                   addressText:(NSString *)addressText;
- (instancetype)initWithUserId:(NSString *)userId
                      latitude:(double)latitude
                     longitude:(double)longitude
                     timestamp:(NSTimeInterval)timestamp
                 timestampText:(NSString *)timestampText
                accuracyMeters:(double)accuracyMeters
                   addressText:(NSString *)addressText
                integrityFlags:(int)integrityFlags
                         trust:(double)trust NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
@end

/// 混编示例：Objective-C 打卡结果类。
@interface LXMObjCAttendanceResult : NSObject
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
@property (nonatomic, assign, readonly) double latitude;
@property (nonatomic, assign, readonly) double longitude;
@property (nonatomic, copy, readonly) NSString *integrity;
@property (nonatomic, copy, readonly) NSString *plainText;
@end

/// 混编示例：Objective-C 服务类，内部调用核心 C API。
@interface LXMObjCAttendanceService : NSObject
@property (nonatomic, strong, readonly) LXMObjCAttendanceConfig *config;

+ (NSString *)implementationLanguage;
- (instancetype)initWithConfig:(LXMObjCAttendanceConfig *)config NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
- (nullable LXMObjCAttendanceResult *)checkIn:(LXMObjCAttendancePunch *)punch NS_SWIFT_NAME(checkIn(_:));
@end

NS_ASSUME_NONNULL_END