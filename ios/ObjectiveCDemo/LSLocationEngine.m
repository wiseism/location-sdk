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

@implementation LSLocationEngine {
    ls_engine *_handle;
    NSString *_creationError;
}

- (instancetype)initWithOrigin:(CLLocationCoordinate2D)origin
                       plugins:(nullable LSLocationEnginePlugins *)plugins {
    self = [super init];
    if (self) {
        const ls_geo_point point = {origin.latitude, origin.longitude, 0.0};
        _handle = ls_engine_create_with_plugin_names(
            &point, NULL, plugins.outlier.UTF8String, plugins.fusion.UTF8String,
            plugins.filter.UTF8String, plugins.pdr.UTF8String, plugins.geofence.UTF8String);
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

@end
