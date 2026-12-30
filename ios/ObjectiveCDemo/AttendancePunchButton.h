#import <UIKit/UIKit.h>

NS_ASSUME_NONNULL_BEGIN

/// 212pt 圆形打卡按钮（对齐 Android PunchButtonView）：
/// 外圈光晕、描边环、白色圆盘 + 实时时钟 + 状态提示。
@interface AttendancePunchButton : UIControl
@property (nonatomic, copy, readonly) NSString *punchState;
- (void)setPunchState:(NSString *)state timeText:(NSString *)timeText hintText:(NSString *)hintText;
@end

NS_ASSUME_NONNULL_END