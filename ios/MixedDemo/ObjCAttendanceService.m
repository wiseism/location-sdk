#import "ObjCAttendanceService.h"
#import <string.h>
#import "location_sdk/c_api.h"

@interface LXMObjCAttendanceResult ()
- (instancetype)initWithRawResult:(const ls_attendance_result *)raw;
@end

@implementation LXMObjCAttendanceConfig

- (instancetype)initWithOfficeLatitude:(double)officeLatitude
                             longitude:(double)officeLongitude
                          radiusMeters:(double)radiusMeters
                            officeName:(NSString *)officeName {
    self = [super init];
    if (self) {
        _officeLatitude = officeLatitude;
        _officeLongitude = officeLongitude;
        _radiusMeters = radiusMeters;
        _officeName = [officeName copy];
    }
    return self;
}

@end

@implementation LXMObjCAttendancePunch

- (instancetype)initWithUserId:(NSString *)userId
                      latitude:(double)latitude
                     longitude:(double)longitude
                     timestamp:(NSTimeInterval)timestamp
                 timestampText:(NSString *)timestampText
                accuracyMeters:(double)accuracyMeters
                   addressText:(NSString *)addressText {
    return [self initWithUserId:userId
                       latitude:latitude
                      longitude:longitude
                      timestamp:timestamp
                  timestampText:timestampText
                 accuracyMeters:accuracyMeters
                    addressText:addressText
                 integrityFlags:0
                          trust:1.0];
}

- (instancetype)initWithUserId:(NSString *)userId
                      latitude:(double)latitude
                     longitude:(double)longitude
                     timestamp:(NSTimeInterval)timestamp
                 timestampText:(NSString *)timestampText
                accuracyMeters:(double)accuracyMeters
                   addressText:(NSString *)addressText
                integrityFlags:(int)integrityFlags
                         trust:(double)trust {
    self = [super init];
    if (self) {
        _userId = [userId copy];
        _latitude = latitude;
        _longitude = longitude;
        _timestamp = timestamp;
        _timestampText = [timestampText copy];
        _accuracyMeters = accuracyMeters;
        _addressText = [addressText copy];
        _integrityFlags = integrityFlags;
        _trust = trust;
    }
    return self;
}

@end

@implementation LXMObjCAttendanceResult

- (instancetype)initWithRawResult:(const ls_attendance_result *)raw {
    self = [super init];
    if (self) {
        _success = raw->success != 0;
        _status = [NSString stringWithUTF8String:raw->status] ?: @"UNKNOWN";
        _reason = [NSString stringWithUTF8String:raw->reason] ?: @"";
        _userId = [NSString stringWithUTF8String:raw->user_id] ?: @"";
        _timestamp = [NSString stringWithUTF8String:raw->timestamp] ?: @"";
        _address = [NSString stringWithUTF8String:raw->address] ?: @"";
        _officeName = [NSString stringWithUTF8String:raw->office_name] ?: @"";
        _distanceMeters = raw->distance_m;
        _radiusMeters = raw->radius_m;
        _accuracyMeters = raw->accuracy_m;
        _latitude = raw->latitude_deg;
        _longitude = raw->longitude_deg;
        _integrity = [NSString stringWithUTF8String:raw->integrity] ?: @"";
        _plainText = [NSString stringWithUTF8String:raw->plain_text] ?: @"";
    }
    return self;
}

@end

@implementation LXMObjCAttendanceService

+ (NSString *)implementationLanguage {
    return @"Objective-C";
}

- (instancetype)initWithConfig:(LXMObjCAttendanceConfig *)config {
    self = [super init];
    if (self) {
        _config = config;
    }
    return self;
}

- (nullable LXMObjCAttendanceResult *)checkIn:(LXMObjCAttendancePunch *)punch {
    ls_geo_point office = {self.config.officeLatitude, self.config.officeLongitude, 0.0};
    ls_geo_point position = {punch.latitude, punch.longitude, 0.0};
    ls_attendance_result raw;
    memset(&raw, 0, sizeof(raw));
    const int ok = ls_attendance_check_in_ex(&office, self.config.officeName.UTF8String,
                                             self.config.radiusMeters, punch.userId.UTF8String,
                                             &position, punch.timestamp, punch.timestampText.UTF8String,
                                             punch.accuracyMeters, LS_SOURCE_GNSS, punch.trust,
                                             punch.integrityFlags, punch.addressText.UTF8String, &raw);
    if (ok != 1) {
        return nil;
    }
    return [[LXMObjCAttendanceResult alloc] initWithRawResult:&raw];
}

@end