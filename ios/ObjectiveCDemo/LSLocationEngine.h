#import <Foundation/Foundation.h>
#import <CoreLocation/CoreLocation.h>
#import <stdint.h>

NS_ASSUME_NONNULL_BEGIN

/// Mirrors ls_algorithm_category without requiring callers to import c_api.h.
typedef NS_ENUM(NSInteger, LSAlgorithmCategory) {
    LSAlgorithmCategoryOutlier = 0,
    LSAlgorithmCategoryFusion = 1,
    LSAlgorithmCategoryFilter = 2,
    LSAlgorithmCategoryPdr = 3,
    LSAlgorithmCategoryGeofence = 4,
    LSAlgorithmCategoryCorrection = 5,
    LSAlgorithmCategorySourcePolicy = 6,
    LSAlgorithmCategoryIndoor = 7,
    LSAlgorithmCategoryIntegrity = 8,
};

typedef NS_ENUM(NSInteger, LSGeofenceState) {
    LSGeofenceStateNotFound = -1,
    LSGeofenceStateUnknown = 0,
    LSGeofenceStateOutside = 1,
    LSGeofenceStateInside = 2,
};

/// Algorithm metadata discovered from the native plugin registry.
@interface LSAlgorithmInfo : NSObject
@property (nonatomic, assign, readonly) LSAlgorithmCategory category;
@property (nonatomic, copy, readonly) NSString *name;
@property (nonatomic, copy, readonly) NSString *summary;
@property (nonatomic, assign, readonly, getter=isDefault) BOOL isDefault;
@end

/// Algorithm plugin names used when creating LSLocationEngine.
@interface LSLocationEnginePlugins : NSObject
@property (nonatomic, copy) NSString *outlier;
@property (nonatomic, copy) NSString *fusion;
@property (nonatomic, copy) NSString *filter;
@property (nonatomic, copy) NSString *pdr;
@property (nonatomic, copy) NSString *geofence;

+ (instancetype)defaultPlugins;
- (instancetype)initWithOutlier:(NSString *)outlier
                         fusion:(NSString *)fusion
                         filter:(NSString *)filter
                            pdr:(NSString *)pdr
                       geofence:(NSString *)geofence NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
@end

/// Local East/North coordinates in meters.
@interface LSVec2 : NSObject
@property (nonatomic, assign) double eastM;
@property (nonatomic, assign) double northM;
- (instancetype)initWithEastM:(double)eastM northM:(double)northM;
@end

/// Unified configuration object: origin + engine options + plugins.
@interface LSLocationClientConfig : NSObject
@property (nonatomic, assign) CLLocationCoordinate2D origin;
@property (nonatomic, strong) LSLocationEnginePlugins *plugins;
@property (nonatomic, assign) BOOL enablePdr;
@property (nonatomic, assign) double fusionWindowS;
@property (nonatomic, assign) double gnssGapPdrAfterS;

- (instancetype)initWithOrigin:(CLLocationCoordinate2D)origin
                       plugins:(nullable LSLocationEnginePlugins *)plugins
                     enablePdr:(BOOL)enablePdr
                 fusionWindowS:(double)fusionWindowS
               gnssGapPdrAfterS:(double)gnssGapPdrAfterS;
@end

@interface LSLocationSample : NSObject
@property (nonatomic, assign) double timestampS;
@property (nonatomic, assign) double latitudeDeg;
@property (nonatomic, assign) double longitudeDeg;
@property (nonatomic, assign) double altitudeM;
@property (nonatomic, assign) double accuracyM;
@property (nonatomic, assign) NSInteger source;
@property (nonatomic, assign) double trust;
- (instancetype)initWithTimestampS:(double)timestampS
                       latitudeDeg:(double)latitudeDeg
                      longitudeDeg:(double)longitudeDeg
                         altitudeM:(double)altitudeM
                         accuracyM:(double)accuracyM
                            source:(NSInteger)source
                             trust:(double)trust;
@end

@interface LSImuSample : NSObject
@property (nonatomic, assign) double timestampS;
@property (nonatomic, assign) double ax;
@property (nonatomic, assign) double ay;
@property (nonatomic, assign) double az;
@property (nonatomic, assign) double gx;
@property (nonatomic, assign) double gy;
@property (nonatomic, assign) double gz;
- (instancetype)initWithTimestampS:(double)timestampS
                                ax:(double)ax ay:(double)ay az:(double)az
                                gx:(double)gx gy:(double)gy gz:(double)gz;
@end

@interface LSFenceOptions : NSObject
@property (nonatomic, assign) int64_t minDwellMs;
@property (nonatomic, assign) int64_t exitGraceMs;
@property (nonatomic, assign) double enterMarginM;
@property (nonatomic, assign) double exitMarginM;
@end

@interface LSLocationEstimate : NSObject
@property (nonatomic, assign, readonly) BOOL valid;
@property (nonatomic, assign, readonly) double timestampS;
@property (nonatomic, assign, readonly) double eastM;
@property (nonatomic, assign, readonly) double northM;
@property (nonatomic, assign, readonly) double latitudeDeg;
@property (nonatomic, assign, readonly) double longitudeDeg;
@property (nonatomic, assign, readonly) double altitudeM;
@property (nonatomic, assign, readonly) double velocityEastMps;
@property (nonatomic, assign, readonly) double velocityNorthMps;
@property (nonatomic, assign, readonly) double accuracyM;
@property (nonatomic, assign, readonly) double nis;
@property (nonatomic, assign, readonly) BOOL accepted;
@property (nonatomic, assign, readonly) BOOL outlierRejected;
@property (nonatomic, assign, readonly) NSInteger outlierReason;
@property (nonatomic, assign, readonly) BOOL kalmanGated;
@property (nonatomic, assign, readonly) BOOL pdrOnly;
@property (nonatomic, assign, readonly) NSInteger source;
@end

@interface LSGeofenceEvent : NSObject
@property (nonatomic, copy, readonly) NSString *geofenceId;
@property (nonatomic, assign, readonly) NSInteger type;
@property (nonatomic, assign, readonly) int64_t timestampMs;
@property (nonatomic, assign, readonly) double eastM;
@property (nonatomic, assign, readonly) double northM;
@property (nonatomic, assign, readonly) double signedDistanceM;
@property (nonatomic, assign, readonly) double insideProbability;
@property (nonatomic, assign, readonly) int64_t insideDurationMs;
@end

/// Thin Objective-C facade over the C ABI plugin-aware LocationEngine factory.
@interface LSLocationEngine : NSObject
@property (nonatomic, assign, readonly, getter=isValid) BOOL valid;
@property (nonatomic, copy, readonly) NSString *creationError;

- (instancetype)initWithOrigin:(CLLocationCoordinate2D)origin
                       plugins:(nullable LSLocationEnginePlugins *)plugins;
- (instancetype)initWithOrigin:(CLLocationCoordinate2D)origin
                       plugins:(nullable LSLocationEnginePlugins *)plugins
                     enablePdr:(BOOL)enablePdr
                 fusionWindowS:(double)fusionWindowS
               gnssGapPdrAfterS:(double)gnssGapPdrAfterS NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

+ (NSArray<LSAlgorithmInfo *> *)availableAlgorithms;
- (nullable LSLocationEnginePlugins *)activePlugins;

- (void)reset;
- (void)close;
- (nullable LSLocationEstimate *)ingestSample:(LSLocationSample *)sample;
- (nullable LSLocationEstimate *)ingestNmea:(NSString *)line timestampS:(double)timestampS;
- (nullable LSLocationEstimate *)ingestImu:(LSImuSample *)sample;
- (BOOL)addCircleFence:(NSString *)fenceId
            centerEast:(double)centerEast
           centerNorth:(double)centerNorth
                radius:(double)radius
               options:(nullable LSFenceOptions *)options;
- (BOOL)addPolygonFence:(NSString *)fenceId
               vertices:(NSArray<LSVec2 *> *)vertices
                options:(nullable LSFenceOptions *)options;
- (BOOL)removeFence:(NSString *)fenceId;
- (LSGeofenceState)geofenceState:(NSString *)fenceId;
- (NSArray<LSGeofenceEvent *> *)pollEvents:(NSUInteger)maxEvents;
@end

/// Unified client name mirroring LocationClient on other platforms.
@interface LSLocationClient : LSLocationEngine
- (instancetype)initWithConfig:(LSLocationClientConfig *)config;
@end

/// Module-level metadata and discovery helpers.
@interface LSLocationSdk : NSObject
+ (NSString *)version;
+ (NSString *)lastError;
+ (NSArray<LSAlgorithmInfo *> *)availableAlgorithms;
+ (LSLocationEnginePlugins *)defaultPlugins;
+ (nullable LSLocationClient *)createClientWithConfig:(LSLocationClientConfig *)config;
@end

NS_ASSUME_NONNULL_END
