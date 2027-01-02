#import "LSLocationEngine.h"

#import <stdlib.h>
#import <string.h>
#import "location_sdk/c_api.h"

@interface LSAlgorithmInfo ()
@property (nonatomic, assign, readwrite) LSAlgorithmCategory category;
@property (nonatomic, copy, readwrite) NSString *name;
@property (nonatomic, copy, readwrite) NSString *summary;
@property (nonatomic, assign, readwrite, getter=isDefault) BOOL isDefault;
- (instancetype)initWithCategory:(LSAlgorithmCategory)category
                            name:(NSString *)name
                         summary:(NSString *)summary
                       isDefault:(BOOL)isDefault;
@end

@implementation LSAlgorithmInfo

- (instancetype)initWithCategory:(LSAlgorithmCategory)category
                            name:(NSString *)name
                         summary:(NSString *)summary
                       isDefault:(BOOL)isDefault {
    self = [super init];
    if (self) {
        _category = category;
        _name = [name copy];
        _summary = [summary copy];
        _isDefault = isDefault;
    }
    return self;
}

@end

@implementation LSLocationEnginePlugins

+ (instancetype)defaultPlugins {
    return [[self alloc] initWithOutlier:@"hampel_speed_gate"
                                  fusion:@"weighted_irls"
                                  filter:@"kalman_cv"
                                     pdr:@"weinberg_pdr"
                                geofence:@"hysteresis_sdf"];
}

- (instancetype)initWithOutlier:(NSString *)outlier
                         fusion:(NSString *)fusion
                         filter:(NSString *)filter
                            pdr:(NSString *)pdr
                       geofence:(NSString *)geofence {
    self = [super init];
    if (self) {
        _outlier = [outlier copy];
        _fusion = [fusion copy];
        _filter = [filter copy];
        _pdr = [pdr copy];
        _geofence = [geofence copy];
    }
    return self;
}

@end

@implementation LSVec2

- (instancetype)initWithEastM:(double)eastM northM:(double)northM {
    self = [super init];
    if (self) {
        _eastM = eastM;
        _northM = northM;
    }
    return self;
}

@end

@implementation LSLocationClientConfig

- (instancetype)initWithOrigin:(CLLocationCoordinate2D)origin
                       plugins:(nullable LSLocationEnginePlugins *)plugins
                     enablePdr:(BOOL)enablePdr
                 fusionWindowS:(double)fusionWindowS
               gnssGapPdrAfterS:(double)gnssGapPdrAfterS {
    self = [super init];
    if (self) {
        _origin = origin;
        _plugins = plugins ?: [LSLocationEnginePlugins defaultPlugins];
        _enablePdr = enablePdr;
        _fusionWindowS = fusionWindowS;
        _gnssGapPdrAfterS = gnssGapPdrAfterS;
    }
    return self;
}

@end

@implementation LSLocationSample

- (instancetype)initWithTimestampS:(double)timestampS
                       latitudeDeg:(double)latitudeDeg
                      longitudeDeg:(double)longitudeDeg
                         altitudeM:(double)altitudeM
                         accuracyM:(double)accuracyM
                            source:(NSInteger)source
                             trust:(double)trust {
    self = [super init];
    if (self) {
        _timestampS = timestampS;
        _latitudeDeg = latitudeDeg;
        _longitudeDeg = longitudeDeg;
        _altitudeM = altitudeM;
        _accuracyM = accuracyM;
        _source = source;
        _trust = trust;
    }
    return self;
}

@end

@implementation LSImuSample

- (instancetype)initWithTimestampS:(double)timestampS
                                ax:(double)ax ay:(double)ay az:(double)az
                                gx:(double)gx gy:(double)gy gz:(double)gz {
    self = [super init];
    if (self) {
        _timestampS = timestampS;
        _ax = ax;
        _ay = ay;
        _az = az;
        _gx = gx;
        _gy = gy;
        _gz = gz;
    }
    return self;
}

@end

@implementation LSFenceOptions
@end

@interface LSLocationEstimate ()
@property (nonatomic, assign, readwrite) BOOL valid;
@property (nonatomic, assign, readwrite) double timestampS;
@property (nonatomic, assign, readwrite) double eastM;
@property (nonatomic, assign, readwrite) double northM;
@property (nonatomic, assign, readwrite) double latitudeDeg;
@property (nonatomic, assign, readwrite) double longitudeDeg;
@property (nonatomic, assign, readwrite) double altitudeM;
@property (nonatomic, assign, readwrite) double velocityEastMps;
@property (nonatomic, assign, readwrite) double velocityNorthMps;
@property (nonatomic, assign, readwrite) double accuracyM;
@property (nonatomic, assign, readwrite) double nis;
@property (nonatomic, assign, readwrite) BOOL accepted;
@property (nonatomic, assign, readwrite) BOOL outlierRejected;
@property (nonatomic, assign, readwrite) NSInteger outlierReason;
@property (nonatomic, assign, readwrite) BOOL kalmanGated;
@property (nonatomic, assign, readwrite) BOOL pdrOnly;
@property (nonatomic, assign, readwrite) NSInteger source;
@end

@implementation LSLocationEstimate
@end

@interface LSGeofenceEvent ()
@property (nonatomic, copy, readwrite) NSString *geofenceId;
@property (nonatomic, assign, readwrite) NSInteger type;
@property (nonatomic, assign, readwrite) int64_t timestampMs;
@property (nonatomic, assign, readwrite) double eastM;
@property (nonatomic, assign, readwrite) double northM;
@property (nonatomic, assign, readwrite) double signedDistanceM;
@property (nonatomic, assign, readwrite) double insideProbability;
@property (nonatomic, assign, readwrite) int64_t insideDurationMs;
@end

@implementation LSGeofenceEvent
@end

static LSLocationEstimate *ConvertEstimate(const ls_estimate *est) {
    LSLocationEstimate *out = [[LSLocationEstimate alloc] init];
    out.valid = est->valid != 0;
    out.timestampS = est->timestamp_s;
    out.eastM = est->east_m;
    out.northM = est->north_m;
    out.latitudeDeg = est->geo.latitude_deg;
    out.longitudeDeg = est->geo.longitude_deg;
    out.altitudeM = est->geo.altitude_m;
    out.velocityEastMps = est->velocity_east_mps;
    out.velocityNorthMps = est->velocity_north_mps;
    out.accuracyM = est->accuracy_m;
    out.nis = est->nis;
    out.accepted = est->measurement_accepted != 0;
    out.outlierRejected = est->outlier_rejected != 0;
    out.outlierReason = est->outlier_reason;
    out.kalmanGated = est->kalman_gated != 0;
    out.pdrOnly = est->pdr_only != 0;
    out.source = est->source;
    return out;
}

@implementation LSLocationEngine {
    ls_engine *_handle;
    NSString *_creationError;
}

- (instancetype)initWithOrigin:(CLLocationCoordinate2D)origin
                       plugins:(nullable LSLocationEnginePlugins *)plugins {
    return [self initWithOrigin:origin
                        plugins:plugins
                      enablePdr:NO
                  fusionWindowS:0.0
                gnssGapPdrAfterS:0.0];
}

- (instancetype)initWithOrigin:(CLLocationCoordinate2D)origin
                       plugins:(nullable LSLocationEnginePlugins *)plugins
                     enablePdr:(BOOL)enablePdr
                 fusionWindowS:(double)fusionWindowS
               gnssGapPdrAfterS:(double)gnssGapPdrAfterS {
    self = [super init];
    if (self) {
        const ls_geo_point point = {origin.latitude, origin.longitude, 0.0};
        ls_engine_config config = {0};
        config.enable_pdr = enablePdr ? 1 : 0;
        config.fusion_window_s = fusionWindowS;
        config.gnss_gap_pdr_after_s = gnssGapPdrAfterS;
        LSLocationEnginePlugins *resolved = plugins ?: [LSLocationEnginePlugins defaultPlugins];
        _handle = ls_engine_create_with_plugin_names(
            &point, &config, resolved.outlier.UTF8String, resolved.fusion.UTF8String,
            resolved.filter.UTF8String, resolved.pdr.UTF8String, resolved.geofence.UTF8String);
        if (_handle == NULL) {
            const char *error = ls_last_error();
            _creationError = error != NULL ? [NSString stringWithUTF8String:error] : @"failed to create engine";
        } else {
            _creationError = @"";
        }
    }
    return self;
}

- (void)dealloc {
    if (_handle != NULL) {
        ls_engine_destroy(_handle);
        _handle = NULL;
    }
}

- (BOOL)isValid { return _handle != NULL; }

- (NSString *)creationError { return _creationError ?: @""; }

+ (NSArray<LSAlgorithmInfo *> *)availableAlgorithms {
    const int count = ls_algorithm_count();
    if (count <= 0) return @[];
    ls_algorithm_info *infos = (ls_algorithm_info *)calloc((size_t)count, sizeof(ls_algorithm_info));
    if (infos == NULL) return @[];
    const int written = ls_algorithm_list(infos, count);
    NSMutableArray<LSAlgorithmInfo *> *result = [NSMutableArray arrayWithCapacity:(NSUInteger)written];
    for (int i = 0; i < written; ++i) {
        NSString *name = [NSString stringWithUTF8String:infos[i].name] ?: @"";
        NSString *summary = [NSString stringWithUTF8String:infos[i].description] ?: @"";
        LSAlgorithmInfo *info = [[LSAlgorithmInfo alloc] initWithCategory:(LSAlgorithmCategory)infos[i].category
                                                                     name:name
                                                                  summary:summary
                                                                isDefault:infos[i].is_default != 0];
        [result addObject:info];
    }
    free(infos);
    return result;
}

- (nullable LSLocationEnginePlugins *)activePlugins {
    if (_handle == NULL) return nil;
    NSString *names[5];
    for (int category = LS_ALGORITHM_OUTLIER; category <= LS_ALGORITHM_GEOFENCE; ++category) {
        char buffer[64] = {0};
        if (!ls_engine_plugin_name(_handle, category, buffer, (int)sizeof(buffer))) {
            return nil;
        }
        names[category] = [NSString stringWithUTF8String:buffer] ?: @"";
    }
    return [[LSLocationEnginePlugins alloc] initWithOutlier:names[LS_ALGORITHM_OUTLIER]
                                                     fusion:names[LS_ALGORITHM_FUSION]
                                                     filter:names[LS_ALGORITHM_FILTER]
                                                        pdr:names[LS_ALGORITHM_PDR]
                                                   geofence:names[LS_ALGORITHM_GEOFENCE]];
}

- (void)reset {
    if (_handle != NULL) ls_engine_reset(_handle);
}

- (void)close {
    if (_handle != NULL) {
        ls_engine_destroy(_handle);
        _handle = NULL;
    }
}

- (nullable LSLocationEstimate *)ingestSample:(LSLocationSample *)sample {
    if (_handle == NULL || sample == nil) return nil;
    ls_estimate est;
    memset(&est, 0, sizeof(est));
    if (!ls_engine_ingest(_handle, sample.timestampS, sample.latitudeDeg, sample.longitudeDeg,
                          sample.altitudeM, sample.accuracyM, (int)sample.source, sample.trust, &est)) {
        return nil;
    }
    return ConvertEstimate(&est);
}

- (nullable LSLocationEstimate *)ingestNmea:(NSString *)line timestampS:(double)timestampS {
    if (_handle == NULL || line == nil) return nil;
    ls_estimate est;
    memset(&est, 0, sizeof(est));
    if (!ls_engine_ingest_nmea(_handle, line.UTF8String, timestampS, &est)) return nil;
    return ConvertEstimate(&est);
}

- (nullable LSLocationEstimate *)ingestImu:(LSImuSample *)sample {
    if (_handle == NULL || sample == nil) return nil;
    ls_estimate est;
    memset(&est, 0, sizeof(est));
    if (!ls_engine_ingest_imu(_handle, sample.timestampS, sample.ax, sample.ay, sample.az,
                              sample.gx, sample.gy, sample.gz, &est)) {
        return nil;
    }
    return ConvertEstimate(&est);
}

- (BOOL)addCircleFence:(NSString *)fenceId
            centerEast:(double)centerEast
           centerNorth:(double)centerNorth
                radius:(double)radius
               options:(nullable LSFenceOptions *)options {
    if (_handle == NULL || fenceId == nil) return NO;
    const int64_t minDwellMs = options != nil ? options.minDwellMs : 0;
    const int64_t exitGraceMs = options != nil ? options.exitGraceMs : 0;
    const double enterMarginM = options != nil ? options.enterMarginM : 0.0;
    const double exitMarginM = options != nil ? options.exitMarginM : 0.0;
    return ls_engine_add_circle_geofence(_handle, fenceId.UTF8String,
                                         (ls_vec2){centerEast, centerNorth}, radius,
                                         minDwellMs, exitGraceMs, enterMarginM, exitMarginM) == 1;
}

- (BOOL)addPolygonFence:(NSString *)fenceId
               vertices:(NSArray<LSVec2 *> *)vertices
                options:(nullable LSFenceOptions *)options {
    if (_handle == NULL || fenceId == nil || vertices.count < 3) return NO;
    const NSUInteger count = vertices.count;
    ls_vec2 *raw = (ls_vec2 *)calloc(count, sizeof(ls_vec2));
    if (raw == NULL) return NO;
    for (NSUInteger i = 0; i < count; ++i) {
        LSVec2 *vertex = vertices[i];
        raw[i].x = vertex.eastM;
        raw[i].y = vertex.northM;
    }
    const int64_t minDwellMs = options != nil ? options.minDwellMs : 0;
    const int64_t exitGraceMs = options != nil ? options.exitGraceMs : 0;
    const double enterMarginM = options != nil ? options.enterMarginM : 0.0;
    const double exitMarginM = options != nil ? options.exitMarginM : 0.0;
    const int ok = ls_engine_add_polygon_geofence(_handle, fenceId.UTF8String, raw, (int)count,
                                                  minDwellMs, exitGraceMs, enterMarginM, exitMarginM);
    free(raw);
    return ok == 1;
}

- (BOOL)removeFence:(NSString *)fenceId {
    if (_handle == NULL || fenceId == nil) return NO;
    return ls_engine_remove_geofence(_handle, fenceId.UTF8String) == 1;
}

- (LSGeofenceState)geofenceState:(NSString *)fenceId {
    if (_handle == NULL || fenceId == nil) return LSGeofenceStateNotFound;
    return (LSGeofenceState)ls_engine_geofence_state(_handle, fenceId.UTF8String);
}

- (NSArray<LSGeofenceEvent *> *)pollEvents:(NSUInteger)maxEvents {
    if (_handle == NULL || maxEvents == 0) return @[];
    ls_geofence_event *buffer = (ls_geofence_event *)calloc(maxEvents, sizeof(ls_geofence_event));
    if (buffer == NULL) return @[];
    const int count = ls_engine_poll_geofence_events(_handle, buffer, (int)maxEvents);
    NSMutableArray<LSGeofenceEvent *> *events = [NSMutableArray arrayWithCapacity:(NSUInteger)count];
    for (int i = 0; i < count; ++i) {
        const ls_geofence_event *raw = &buffer[i];
        LSGeofenceEvent *event = [[LSGeofenceEvent alloc] init];
        event.geofenceId = [NSString stringWithUTF8String:raw->geofence_id] ?: @"";
        event.type = raw->type;
        event.timestampMs = raw->timestamp_ms;
        event.eastM = raw->east_m;
        event.northM = raw->north_m;
        event.signedDistanceM = raw->signed_distance_m;
        event.insideProbability = raw->inside_probability;
        event.insideDurationMs = raw->inside_duration_ms;
        [events addObject:event];
    }
    free(buffer);
    return events;
}

@end

@implementation LSLocationClient

- (instancetype)initWithConfig:(LSLocationClientConfig *)config {
    self = [super initWithOrigin:config.origin
                         plugins:config.plugins
                       enablePdr:config.enablePdr
                   fusionWindowS:config.fusionWindowS
                 gnssGapPdrAfterS:config.gnssGapPdrAfterS];
    return self;
}

@end

@implementation LSLocationSdk

+ (NSString *)version {
    const char *value = ls_version();
    return value != NULL ? ([NSString stringWithUTF8String:value] ?: @"") : @"";
}

+ (NSString *)lastError {
    const char *value = ls_last_error();
    return value != NULL ? ([NSString stringWithUTF8String:value] ?: @"") : @"";
}

+ (NSArray<LSAlgorithmInfo *> *)availableAlgorithms {
    return [LSLocationEngine availableAlgorithms];
}

+ (LSLocationEnginePlugins *)defaultPlugins {
    // ls_algorithm_default_name() returns a thread-local buffer reused by the next call,
    // so copy each name into an NSString immediately before querying the next category.
    const char *outlierPtr = ls_algorithm_default_name(LS_ALGORITHM_OUTLIER);
    NSString *outlier = outlierPtr != NULL ? [NSString stringWithUTF8String:outlierPtr] : nil;
    const char *fusionPtr = ls_algorithm_default_name(LS_ALGORITHM_FUSION);
    NSString *fusion = fusionPtr != NULL ? [NSString stringWithUTF8String:fusionPtr] : nil;
    const char *filterPtr = ls_algorithm_default_name(LS_ALGORITHM_FILTER);
    NSString *filter = filterPtr != NULL ? [NSString stringWithUTF8String:filterPtr] : nil;
    const char *pdrPtr = ls_algorithm_default_name(LS_ALGORITHM_PDR);
    NSString *pdr = pdrPtr != NULL ? [NSString stringWithUTF8String:pdrPtr] : nil;
    const char *geofencePtr = ls_algorithm_default_name(LS_ALGORITHM_GEOFENCE);
    NSString *geofence = geofencePtr != NULL ? [NSString stringWithUTF8String:geofencePtr] : nil;
    if (outlier == nil || fusion == nil || filter == nil || pdr == nil || geofence == nil) {
        return [LSLocationEnginePlugins defaultPlugins];
    }
    return [[LSLocationEnginePlugins alloc] initWithOutlier:outlier
                                                     fusion:fusion
                                                     filter:filter
                                                        pdr:pdr
                                                   geofence:geofence];
}

+ (nullable LSLocationClient *)createClientWithConfig:(LSLocationClientConfig *)config {
    if (config == nil) return nil;
    LSLocationClient *client = [[LSLocationClient alloc] initWithConfig:config];
    return client.isValid ? client : nil;
}

@end
