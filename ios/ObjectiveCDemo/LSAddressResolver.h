#import <Foundation/Foundation.h>
#import <CoreLocation/CoreLocation.h>

NS_ASSUME_NONNULL_BEGIN

typedef void (^LSAddressCompletion)(NSString * _Nullable address);

/// Objective-C 反向地理编码管线（对应 Android `AddressResolver` / H5 `attendance.js` / Swift `AttendanceAddressResolver`）：
/// - 55 m 网格缓存，30 分钟 TTL
/// - 同网格并发请求合并
/// - 1100 ms 令牌桶限流（MapKit 地理编码本地节流约 50 次/分钟）
/// - 失败后 30 s 内快速失败
/// - 1500 ms 超时；回调总在主线程
/// - iOS 26+ 使用 `MKReverseGeocodingRequest`，低版本回退 `CLGeocoder`
@interface LSAddressResolver : NSObject
+ (instancetype)sharedResolver;
- (void)resolveLocation:(CLLocation *)location completion:(LSAddressCompletion)completion;
+ (NSString *)gridKeyForLatitude:(double)latitude longitude:(double)longitude;
+ (NSString *)placeholderForLocation:(CLLocation *)location;
- (void)clearCache;
@end

NS_ASSUME_NONNULL_END
