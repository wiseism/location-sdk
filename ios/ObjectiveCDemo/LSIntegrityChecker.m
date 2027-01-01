#import "LSIntegrityChecker.h"
#import <TargetConditionals.h>
#import <stdlib.h>

static const int LSIntegrityBlockingMask =
    LSIntegrityFlagMockLocation | LSIntegrityFlagEmulator |
    LSIntegrityFlagRootedOrJailbroken | LSIntegrityFlagVirtualLocationApp;

@implementation LSIntegrityResult

- (instancetype)initWithFlags:(int)flags trust:(double)trust label:(NSString *)label {
    self = [super init];
    if (self) {
        _flags = flags;
        _trust = trust;
        _label = [label copy];
    }
    return self;
}

@end

@implementation LSIntegrityChecker

+ (NSString *)nameForFlags:(int)flags {
    if ((flags & LSIntegrityFlagMockLocation) != 0) return @"mock_location";
    if ((flags & LSIntegrityFlagVirtualLocationApp) != 0) return @"virtual_location_app";
    if ((flags & LSIntegrityFlagRootedOrJailbroken) != 0) return @"rooted_or_jailbroken";
    if ((flags & LSIntegrityFlagEmulator) != 0) return @"emulator";
    if ((flags & LSIntegrityFlagDeveloperOptions) != 0) return @"developer_options";
    if ((flags & LSIntegrityFlagUSBDebugging) != 0) return @"usb_debugging";
    if (flags != 0) return @"unknown_integrity_flag";
    return @"ok";
}

+ (LSIntegrityResult *)evaluateLocation:(nullable CLLocation *)location {
    const char *forcedEnv = getenv("ATTENDANCE_FORCE_INTEGRITY_FLAGS");
    if (forcedEnv != NULL) {
        int forced = atoi(forcedEnv);
        double trust = (forced & LSIntegrityBlockingMask) != 0 ? 0.2 : 1.0;
        return [[LSIntegrityResult alloc] initWithFlags:forced
                                                   trust:trust
                                                   label:[self nameForFlags:forced]];
    }

    int flags = LSIntegrityFlagOk;
#if TARGET_OS_IPHONE
    if (@available(iOS 15.0, *)) {
        CLLocationSourceInformation *info = location.sourceInformation;
        if (info.isSimulatedBySoftware || info.isProducedByAccessory) {
            flags |= LSIntegrityFlagMockLocation;
        }
    }
#endif
#if TARGET_OS_IPHONE && !TARGET_OS_SIMULATOR
    if (getenv("DYLD_INSERT_LIBRARIES") != NULL) {
        flags |= LSIntegrityFlagRootedOrJailbroken;
    } else {
        NSArray<NSString *> *suspiciousPaths = @[
            @"/Applications/Cydia.app",
            @"/Applications/Sileo.app",
            @"/Library/MobileSubstrate/MobileSubstrate.dylib",
            @"/bin/bash",
            @"/usr/sbin/sshd",
            @"/etc/apt",
            @"/private/var/lib/apt",
            @"/private/var/lib/cydia",
            @"/var/jb"
        ];
        for (NSString *path in suspiciousPaths) {
            if ([NSFileManager.defaultManager fileExistsAtPath:path]) {
                flags |= LSIntegrityFlagRootedOrJailbroken;
                break;
            }
        }
    }
#endif
    double trust = (flags & LSIntegrityBlockingMask) != 0 ? 0.2 : 1.0;
    return [[LSIntegrityResult alloc] initWithFlags:flags
                                               trust:trust
                                               label:[self nameForFlags:flags]];
}

@end
