#import <Foundation/Foundation.h>
#import <CoreLocation/CoreLocation.h>
#import "AttendanceService.h"
#import "AttendanceLogStore.h"
#import "LSIntegrityChecker.h"
#import "LSLocationEngine.h"

static NSDictionary *RunCase(NSString *name, LSAttendanceService *service, LSAttendancePunch *punch,
                             NSString *expectedStatus, NSString *expectedAddress, NSMutableArray *failures) {
    LSAttendanceResult *result = [service checkIn:punch];
    NSMutableArray<NSString *> *problems = [NSMutableArray array];
    if (result == nil) {
        [problems addObject:@"checkIn returned nil"];
    } else {
        if (![result.status isEqualToString:expectedStatus]) {
            [problems addObject:[NSString stringWithFormat:@"status %@ != %@", result.status, expectedStatus]];
        }
        if (![result.address isEqualToString:expectedAddress]) {
            [problems addObject:[NSString stringWithFormat:@"address %@ != %@", result.address, expectedAddress]];
        }
        if (![result.plainText containsString:[@"address=" stringByAppendingString:expectedAddress]]) {
            [problems addObject:@"plainText missing address"];
        }
        if (![result.plainText containsString:@"integrity="] || result.integrity.length == 0) {
            [problems addObject:@"plainText/result missing integrity"];
        }
    }
    BOOL passed = problems.count == 0;
    if (!passed) {
        [failures addObjectsFromArray:problems];
    }
    NSDictionary *dictionary = @{
        @"name": name,
        @"passed": @(passed),
        @"status": result.status ?: @"",
        @"address": result.address ?: @"",
        @"distanceM": @(result.distanceMeters),
        @"radiusM": @(result.radiusMeters),
        @"integrity": result.integrity ?: @""
    };
    NSLog(@"%@: %@ (%@, %@)", passed ? @"PASS" : @"FAIL", name, dictionary[@"status"], dictionary[@"address"]);
    return dictionary;
}

int main(int argc, const char *argv[]) {
    @autoreleasepool {
        NSString *reportPath = argc > 1 ? [NSString stringWithUTF8String:argv[1]]
                                        : @"benchmark_results/ios_objc_attendance_report.json";
        CLLocationCoordinate2D office = CLLocationCoordinate2DMake(31.8206, 117.2272);
        LSAttendanceConfig *config = [[LSAttendanceConfig alloc] initWithOffice:office
                                                                   radiusMeters:50.0
                                                                     officeName:@"Hefei HQ"];
        LSAttendanceService *service = [[LSAttendanceService alloc] initWithConfig:config];
        NSMutableArray *failures = [NSMutableArray array];
        NSMutableArray *cases = [NSMutableArray array];

        CLLocationCoordinate2D inside = CLLocationCoordinate2DMake(31.8206 + 10.0 / 111319.49, 117.2272);
        LSAttendancePunch *insidePunch = [[LSAttendancePunch alloc] initWithUserId:@"U1001"
                                                                         position:inside
                                                                        timestamp:1700000000.0
                                                                    timestampText:@""
                                                                   accuracyMeters:5.0
                                                                      addressText:@"安徽省合肥市蜀山区黄山路1号"];
        [cases addObject:RunCase(@"inside_success_street_address", service, insidePunch, @"SUCCESS",
                                 @"安徽省合肥市蜀山区黄山路1号", failures)];

        CLLocationCoordinate2D outside = CLLocationCoordinate2DMake(31.851771, 117.366381);
        LSAttendancePunch *outsidePunch = [[LSAttendancePunch alloc] initWithUserId:@"U1001"
                                                                          position:outside
                                                                         timestamp:1700000001.0
                                                                     timestampText:@""
                                                                    accuracyMeters:30.0
                                                                       addressText:@""];
        [cases addObject:RunCase(@"outside_radius_coordinate_fallback", service, outsidePunch, @"OUTSIDE",
                                 @"31.851771,117.366381", failures)];

        LSAttendanceConfig *tightConfig = [[LSAttendanceConfig alloc] initWithOffice:office
                                                                       radiusMeters:5.0
                                                                         officeName:@"Hefei HQ"];
        LSAttendanceService *tightService = [[LSAttendanceService alloc] initWithConfig:tightConfig];
        [cases addObject:RunCase(@"configurable_radius_x", tightService, insidePunch, @"OUTSIDE",
                                 @"安徽省合肥市蜀山区黄山路1号", failures)];

        // P0 integrity: mock-location flag is rejected and audited.
        LSAttendancePunch *mockPunch = [[LSAttendancePunch alloc] initWithUserId:@"U1001"
                                                                        position:inside
                                                                       timestamp:1700000003.0
                                                                   timestampText:@""
                                                                  accuracyMeters:5.0
                                                                     addressText:@"安徽省合肥市蜀山区黄山路1号"
                                                                  integrityFlags:LSIntegrityFlagMockLocation
                                                                           trust:0.2];
        [cases addObject:RunCase(@"mock_location_rejected_and_audited", service, mockPunch,
                                 @"REJECTED_INTEGRITY", @"安徽省合肥市蜀山区黄山路1号", failures)];

        LSIntegrityResult *defaultIntegrity = [LSIntegrityChecker evaluateLocation:nil];
        BOOL integrityOK = defaultIntegrity.flags == LSIntegrityFlagOk
            && [defaultIntegrity.label isEqualToString:@"ok"] && defaultIntegrity.trust == 1.0;
        if (!integrityOK) {
            [failures addObject:@"default LSIntegrityChecker result wrong"];
        }
        [cases addObject:@{@"name": @"integrity_checker_default", @"passed": @(integrityOK)}];

        // Plain-text attendance.log store.
        NSString *tempLog = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ls_objc_attendance_test.log"];
        [NSFileManager.defaultManager removeItemAtPath:tempLog error:nil];
        LSAttendanceLogStore *store = [[LSAttendanceLogStore alloc] initWithFileURL:[NSURL fileURLWithPath:tempLog]];
        NSError *writeError = nil;
        BOOL logOK = [store appendLine:@"time=2026-12-30T01:00:00+08:00\tuser_id=U1001\tresult=SUCCESS"
                                 error:&writeError];
        NSArray<NSString *> *lines = [store loadLines];
        logOK = logOK && lines.count == 1 && [lines.firstObject containsString:@"result=SUCCESS"];
        if (!logOK) {
            [failures addObject:@"attendance.log append/load failed"];
        }
        [cases addObject:@{@"name": @"plain_text_log_store", @"passed": @(logOK)}];
        [NSFileManager.defaultManager removeItemAtPath:tempLog error:nil];

        // Pluggable algorithm registry and runtime selection.
        NSArray<LSAlgorithmInfo *> *algorithms = [LSLocationEngine availableAlgorithms];
        BOOL foundDefaultFilter = NO;
        BOOL foundInstantGeofence = NO;
        for (LSAlgorithmInfo *info in algorithms) {
            if (info.category == LSAlgorithmCategoryFilter && [info.name isEqualToString:@"kalman_cv"] && info.isDefault) {
                foundDefaultFilter = YES;
            }
            if (info.category == LSAlgorithmCategoryGeofence && [info.name isEqualToString:@"instant_geofence"]) {
                foundInstantGeofence = YES;
            }
        }
        LSLocationEnginePlugins *plugins = [[LSLocationEnginePlugins alloc] initWithOutlier:@"speed_gate"
                                                                                     fusion:@"weighted_mean"
                                                                                     filter:@"kalman_cv_fixed_q"
                                                                                        pdr:@"fixed_stride_pdr"
                                                                                   geofence:@"instant_geofence"];
        LSLocationEngine *pluginEngine = [[LSLocationEngine alloc] initWithOrigin:office plugins:plugins];
        LSLocationEnginePlugins *active = pluginEngine.activePlugins;
        BOOL activeOK = pluginEngine.isValid && [active.outlier isEqualToString:@"speed_gate"]
            && [active.fusion isEqualToString:@"weighted_mean"]
            && [active.filter isEqualToString:@"kalman_cv_fixed_q"]
            && [active.pdr isEqualToString:@"fixed_stride_pdr"]
            && [active.geofence isEqualToString:@"instant_geofence"];
        LSLocationEnginePlugins *badPlugins = [[LSLocationEnginePlugins alloc] initWithOutlier:@"no_such_plugin"
                                                                                       fusion:@"weighted_irls"
                                                                                       filter:@"kalman_cv"
                                                                                          pdr:@"weinberg_pdr"
                                                                                     geofence:@"hysteresis_sdf"];
        LSLocationEngine *badEngine = [[LSLocationEngine alloc] initWithOrigin:office plugins:badPlugins];
        BOOL badRejected = !badEngine.isValid && badEngine.activePlugins == nil
            && [badEngine.creationError containsString:@"no_such_plugin"];
        BOOL pluginOK = algorithms.count >= 10 && foundDefaultFilter && foundInstantGeofence
            && activeOK && badRejected;
        if (!pluginOK) {
            [failures addObject:@"pluggable algorithm registry or plugin selection failed"];
        }
        [cases addObject:@{@"name": @"pluggable_algorithm_registry", @"passed": @(pluginOK)}];

        // Unified cross-platform facade: LSLocationSdk + LSLocationClient.
        NSMutableArray<NSString *> *unifiedFailureSteps = [NSMutableArray array];
#define UCHECK(condition, label) \
    do { if (!(condition)) { [unifiedFailureSteps addObject:label]; } } while (0)
        UCHECK([[LSLocationSdk version] isEqualToString:@"0.3.0"], @"version");
        UCHECK([[LSLocationSdk defaultPlugins].filter isEqualToString:@"kalman_cv"],
               @"defaultPlugins");
        UCHECK([LSLocationSdk availableAlgorithms].count >= 10, @"catalog");
        LSLocationClientConfig *clientConfig =
            [[LSLocationClientConfig alloc] initWithOrigin:office
                                                   plugins:plugins
                                                 enablePdr:YES
                                             fusionWindowS:0.5
                                           gnssGapPdrAfterS:2.0];
        LSLocationClient *client = [LSLocationSdk createClientWithConfig:clientConfig];
        UCHECK(client != nil && client.isValid, @"createClient");
        if (client != nil) {
            LSFenceOptions *circleOptions = [[LSFenceOptions alloc] init];
            circleOptions.enterMarginM = 2.0;
            circleOptions.exitMarginM = 2.0;
            UCHECK([client addCircleFence:@"u_office" centerEast:0.0 centerNorth:0.0
                                   radius:20.0 options:circleOptions], @"addCircleFence");
            NSArray<LSVec2 *> *vertices = @[
                [[LSVec2 alloc] initWithEastM:-10 northM:-10],
                [[LSVec2 alloc] initWithEastM:10 northM:-10],
                [[LSVec2 alloc] initWithEastM:10 northM:10],
                [[LSVec2 alloc] initWithEastM:-10 northM:10]
            ];
            UCHECK([client addPolygonFence:@"u_poly" vertices:vertices options:nil],
                   @"addPolygonFence");
            LSLocationSample *sample = [[LSLocationSample alloc] initWithTimestampS:0.0
                                                                        latitudeDeg:office.latitude
                                                                       longitudeDeg:office.longitude
                                                                          altitudeM:30.0
                                                                          accuracyM:5.0
                                                                             source:1
                                                                              trust:1.0];
            LSLocationEstimate *unifiedEstimate = [client ingestSample:sample];
            UCHECK(unifiedEstimate != nil, @"ingest non-nil");
            UCHECK(unifiedEstimate.accepted, @"ingest accepted");
            NSArray<LSGeofenceEvent *> *unifiedEvents = [client pollEvents:8];
            BOOL foundEnter = NO;
            for (LSGeofenceEvent *event in unifiedEvents) {
                if ([event.geofenceId isEqualToString:@"u_office"] && event.type == 1) {
                    foundEnter = YES;
                }
            }
            UCHECK(foundEnter, @"pollEvents u_office ENTER");
            UCHECK([client geofenceState:@"u_poly"] == LSGeofenceStateInside, @"polygon state");
            UCHECK([client removeFence:@"u_poly"], @"removeFence first");
            UCHECK(![client removeFence:@"u_poly"], @"removeFence second");
            [client reset];
            UCHECK([client geofenceState:@"u_office"] == LSGeofenceStateUnknown, @"reset state");

            NSString *nmeaBody = @"GNGGA,120000.00,3149.23600,N,11713.63200,E,1,12,0.9,30.0,M,-5.0,M,,";
            unsigned char checksum = 0;
            const char *bytes = nmeaBody.UTF8String;
            for (size_t i = 0; bytes != NULL && bytes[i] != '\0'; ++i) {
                checksum ^= (unsigned char)bytes[i];
            }
            NSString *nmeaLine = [NSString stringWithFormat:@"$%@*%02X", nmeaBody, checksum];
            LSLocationEstimate *nmeaEstimate = [client ingestNmea:nmeaLine timestampS:10.0];
            UCHECK(nmeaEstimate != nil, @"nmea non-nil");
            UCHECK(nmeaEstimate.valid, @"nmea valid");
            LSImuSample *imu = [[LSImuSample alloc] initWithTimestampS:10.0
                                                                    ax:0.0 ay:0.0 az:9.80665
                                                                    gx:0.0 gy:0.0 gz:0.0];
            UCHECK([client ingestImu:imu] != nil, @"imu non-nil");
            [client close];
            UCHECK(!client.isValid, @"close invalidates client");
        }
        LSLocationEnginePlugins *badUnifiedPlugins =
            [[LSLocationEnginePlugins alloc] initWithOutlier:@"no_such_plugin"
                                                       fusion:@"weighted_irls"
                                                       filter:@"kalman_cv"
                                                          pdr:@"weinberg_pdr"
                                                     geofence:@"hysteresis_sdf"];
        LSLocationClientConfig *badUnifiedConfig =
            [[LSLocationClientConfig alloc] initWithOrigin:office
                                                   plugins:badUnifiedPlugins
                                                 enablePdr:NO
                                             fusionWindowS:0.0
                                           gnssGapPdrAfterS:0.0];
        UCHECK([LSLocationSdk createClientWithConfig:badUnifiedConfig] == nil, @"bad plugin nil");
        UCHECK([[LSLocationSdk lastError] containsString:@"no_such_plugin"], @"bad plugin lastError");
        BOOL unifiedOK = unifiedFailureSteps.count == 0;
        if (!unifiedOK) {
            [failures addObject:[NSString stringWithFormat:@"unified client API failed: %@",
                                                            [unifiedFailureSteps componentsJoinedByString:@","]]];
        }
#undef UCHECK
        [cases addObject:@{@"name": @"unified_client_api", @"passed": @(unifiedOK)}];

        NSDictionary *report = @{
            @"module": @"ios-objc",
            @"cases": cases,
            @"passed": @(failures.count == 0),
            @"failures": failures
        };
        NSData *data = [NSJSONSerialization dataWithJSONObject:report
                                                       options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys
                                                         error:nil];
        if (data != nil) {
            NSURL *url = [NSURL fileURLWithPath:reportPath];
            [NSFileManager.defaultManager createDirectoryAtURL:url.URLByDeletingLastPathComponent
                                   withIntermediateDirectories:YES
                                                    attributes:nil
                                                         error:nil];
            [data writeToURL:url options:NSDataWritingAtomic error:nil];
        }
        if (failures.count == 0) {
            printf("Attendance Objective-C smoke test PASSED (%lu cases)\n", (unsigned long)cases.count);
            return 0;
        }
        for (NSString *failure in failures) {
            fprintf(stderr, "FAIL: %s\n", failure.UTF8String);
        }
        return 1;
    }
}