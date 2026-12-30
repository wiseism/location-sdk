#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/// 纯文本打卡记录存储：文件为沙盒 Documents/attendance.log，一行一条 TSV。
@interface LSAttendanceLogStore : NSObject
@property (nonatomic, strong, readonly) NSURL *fileURL;

- (instancetype)initWithFileURL:(NSURL *)fileURL NS_DESIGNATED_INITIALIZER;
- (instancetype)init;
- (NSArray<NSString *> *)loadLines;
- (BOOL)appendLine:(NSString *)line error:(NSError * _Nullable * _Nullable)error;
- (NSString *)recentTextWithLimit:(NSUInteger)limit;
@end

NS_ASSUME_NONNULL_END