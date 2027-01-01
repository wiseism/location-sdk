#import "AttendanceService.h"
#import <string.h>
#import "location_sdk/c_api.h"

@interface LSAttendanceResult ()
- (instancetype)initWithCFixedResult:(const ls_attendance_result *)raw;
@end

@implementation LSAttendanceConfig

- (instancetype)initWithOffice:(CLLocationCoordinate2D)office
                   radiusMeters:(double)radiusMeters
                     officeName:(NSString *)officeName {
    self = [super init];
    if (self) {
        _office = office;
        _radiusMeters = radiusMeters;
        _officeName = [officeName copy];
    }
    return self;
}

@end

@implementation LSAttendancePunch

- (instancetype)initWithUserId:(NSString *)userId
                      position:(CLLocationCoordinate2D)position
                     timestamp:(NSTimeInterval)timestamp
                 timestampText:(NSString *)timestampText
                accuracyMeters:(double)accuracyMeters
                   addressText:(NSString *)addressText {
    return [self initWithUserId:userId
                       position:position
                      timestamp:timestamp
                  timestampText:timestampText
                 accuracyMeters:accuracyMeters
                    addressText:addressText
                 integrityFlags:0
                          trust:1.0];
}

- (instancetype)initWithUserId:(NSString *)userId
                      position:(CLLocationCoordinate2D)position
                     timestamp:(NSTimeInterval)timestamp
                 timestampText:(NSString *)timestampText
                accuracyMeters:(double)accuracyMeters
                   addressText:(NSString *)addressText
                integrityFlags:(int)integrityFlags
                         trust:(double)trust {
    self = [super init];
    if (self) {
        _userId = [userId copy];
        _position = position;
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

@implementation LSAttendanceResult

- (instancetype)initWithCFixedResult:(const ls_attendance_result *)raw {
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
        _position = CLLocationCoordinate2DMake(raw->latitude_deg, raw->longitude_deg);
        _integrity = [NSString stringWithUTF8String:raw->integrity] ?: @"";
        _plainText = [NSString stringWithUTF8String:raw->plain_text] ?: @"";
    }
    return self;
}

@end

@implementation LSAttendanceService

- (instancetype)initWithConfig:(LSAttendanceConfig *)config {
    self = [super init];
    if (self) {
        _config = config;
    }
    return self;
}

- (nullable LSAttendanceResult *)checkIn:(LSAttendancePunch *)punch {
    ls_geo_point office = {self.config.office.latitude, self.config.office.longitude, 0.0};
    ls_geo_point position = {punch.position.latitude, punch.position.longitude, 0.0};
    ls_attendance_result raw;
    memset(&raw, 0, sizeof(raw));

    const char *officeName = self.config.officeName.UTF8String;
    const char *userId = punch.userId.UTF8String;
    const char *timestampText = punch.timestampText.UTF8String;
    const char *addressText = punch.addressText.UTF8String;

    const int ok = ls_attendance_check_in_ex(&office, officeName, self.config.radiusMeters, userId, &position,
                                             punch.timestamp, timestampText, punch.accuracyMeters,
                                             LS_SOURCE_GNSS, punch.trust, punch.integrityFlags,
                                             addressText, &raw);
    if (ok != 1) {
        return nil;
    }
    return [[LSAttendanceResult alloc] initWithCFixedResult:&raw];
}

@end