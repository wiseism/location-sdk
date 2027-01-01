#import <Foundation/Foundation.h>
#import <CoreLocation/CoreLocation.h>

NS_ASSUME_NONNULL_BEGIN

/// Mirrors ls_algorithm_category without requiring callers to import c_api.h.
typedef NS_ENUM(NSInteger, LSAlgorithmCategory) {
    LSAlgorithmCategoryOutlier = 0,
    LSAlgorithmCategoryFusion = 1,
    LSAlgorithmCategoryFilter = 2,
    LSAlgorithmCategoryPdr = 3,
    LSAlgorithmCategoryGeofence = 4,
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

/// Thin Objective-C facade over the C ABI plugin-aware LocationEngine factory.
@interface LSLocationEngine : NSObject
@property (nonatomic, assign, readonly, getter=isValid) BOOL valid;
@property (nonatomic, copy, readonly) NSString *creationError;

- (instancetype)initWithOrigin:(CLLocationCoordinate2D)origin
                       plugins:(nullable LSLocationEnginePlugins *)plugins NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

+ (NSArray<LSAlgorithmInfo *> *)availableAlgorithms;
- (nullable LSLocationEnginePlugins *)activePlugins;
@end

NS_ASSUME_NONNULL_END
