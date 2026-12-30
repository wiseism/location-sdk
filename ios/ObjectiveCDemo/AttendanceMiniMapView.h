#import <UIKit/UIKit.h>
#import <CoreLocation/CoreLocation.h>

NS_ASSUME_NONNULL_BEGIN

/// 自绘定位示意图（对齐 Android MiniMapView / H5 canvas）：
/// 街区、道路、办公点范围圆、办公点标记、用户点与虚线。
@interface AttendanceMiniMapView : UIView
- (void)updateOffice:(CLLocationCoordinate2D)office
         radiusMeters:(double)radiusMeters
      userCoordinate:(CLLocationCoordinate2D)userCoordinate
             hasUser:(BOOL)hasUser;
@end

NS_ASSUME_NONNULL_END