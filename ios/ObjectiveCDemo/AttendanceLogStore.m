#import "AttendanceLogStore.h"

@implementation LSAttendanceLogStore

- (instancetype)init {
    NSURL *documents = [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory
                                                             inDomains:NSUserDomainMask].firstObject;
    if (documents == nil) {
        documents = [NSURL fileURLWithPath:NSTemporaryDirectory()];
    }
    NSURL *url = [documents URLByAppendingPathComponent:@"attendance.log"];
    return [self initWithFileURL:url];
}

- (instancetype)initWithFileURL:(NSURL *)fileURL {
    self = [super init];
    if (self) {
        _fileURL = fileURL;
    }
    return self;
}

- (NSArray<NSString *> *)loadLines {
    NSString *text = [NSString stringWithContentsOfURL:self.fileURL encoding:NSUTF8StringEncoding error:nil];
    if (text.length == 0) {
        return @[];
    }
    NSMutableArray<NSString *> *lines = [NSMutableArray array];
    for (NSString *line in [text componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet]) {
        if (line.length > 0) {
            [lines addObject:line];
        }
    }
    return lines;
}

- (BOOL)appendLine:(NSString *)line error:(NSError * _Nullable * _Nullable)error {
    NSString *existing = [NSString stringWithContentsOfURL:self.fileURL encoding:NSUTF8StringEncoding error:nil];
    NSString *updated = [existing ?: @"" stringByAppendingFormat:@"%@\n", line];
    return [updated writeToURL:self.fileURL atomically:YES encoding:NSUTF8StringEncoding error:error];
}

- (NSString *)recentTextWithLimit:(NSUInteger)limit {
    NSArray<NSString *> *lines = [self loadLines];
    if (lines.count == 0) {
        return @"(暂无记录)";
    }
    NSUInteger start = lines.count > limit ? lines.count - limit : 0;
    NSArray<NSString *> *recent = [lines subarrayWithRange:NSMakeRange(start, lines.count - start)];
    return [recent componentsJoinedByString:@"\n"];
}

@end