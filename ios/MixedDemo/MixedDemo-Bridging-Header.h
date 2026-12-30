#ifndef MixedDemo_Bridging_Header_h
#define MixedDemo_Bridging_Header_h

// Swift 通过这个 Bridging Header 看到 Objective-C 类。
// Xcode 中把该文件填入 target 的 Objective-C Bridging Header 构建设置；
// CI 中用 swiftc -import-objc-header 传入。
#import "ObjCAttendanceService.h"

#endif /* MixedDemo_Bridging_Header_h */