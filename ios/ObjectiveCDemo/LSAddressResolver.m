#import "LSAddressResolver.h"
#import <MapKit/MapKit.h>
#import <TargetConditionals.h>
#import <Availability.h>
#import <math.h>

static const NSTimeInterval LSAddressCacheTTL = 30 * 60;
static const NSTimeInterval LSAddressFailureInterval = 30;
static const NSTimeInterval LSAddressMinimumRequestInterval = 1.1;
static const NSTimeInterval LSAddressRequestTimeout = 1.5;
static const double LSAddressGridMeters = 55.0;

@interface LSAddressOnceGate : NSObject
- (BOOL)tryFinish;
@end

@implementation LSAddressOnceGate {
    BOOL _finished;
}

- (BOOL)tryFinish {
    @synchronized(self) {
        if (_finished) return NO;
        _finished = YES;
        return YES;
    }
}

@end

@interface LSAddressResolver ()
@property (nonatomic, strong) NSMutableDictionary<NSString *, NSDictionary *> *cache;
@property (nonatomic, strong) NSMutableDictionary<NSString *, NSMutableArray<LSAddressCompletion> *> *pending;
@property (nonatomic, strong) NSMutableDictionary<NSString *, NSNumber *> *failedAt;
@property (nonatomic, assign) NSTimeInterval lastRequestAt;
@property (nonatomic, assign) BOOL hasRequested;
@end

@implementation LSAddressResolver

+ (instancetype)sharedResolver {
    static LSAddressResolver *resolver = nil;
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        resolver = [[LSAddressResolver alloc] init];
    });
    return resolver;
}

- (instancetype)init {
    self = [super init];
    if (self) {
        _cache = [NSMutableDictionary dictionary];
        _pending = [NSMutableDictionary dictionary];
        _failedAt = [NSMutableDictionary dictionary];
        _lastRequestAt = 0;
        _hasRequested = NO;
    }
    return self;
}

- (void)clearCache {
    @synchronized(self) {
        [self.cache removeAllObjects];
        [self.failedAt removeAllObjects];
        [self.pending removeAllObjects];
        self.lastRequestAt = 0;
        self.hasRequested = NO;
    }
}

+ (NSString *)gridKeyForLatitude:(double)latitude longitude:(double)longitude {
    const double metersPerDegLat = 111319.49;
    const double latStep = LSAddressGridMeters / metersPerDegLat;
    const double lonMetersPerDeg = MAX(1.0, metersPerDegLat * fabs(cos(latitude * M_PI / 180.0)));
    const double lonStep = LSAddressGridMeters / lonMetersPerDeg;
    const long long latCell = (long long)floor(latitude / latStep);
    const long long lonCell = (long long)floor(longitude / lonStep);
    return [NSString stringWithFormat:@"%lld,%lld", latCell, lonCell];
}

+ (NSString *)placeholderForLocation:(CLLocation *)location {
    return [NSString stringWithFormat:@"暂未解析到街道地址（坐标 %.6f,%.6f）",
            location.coordinate.latitude, location.coordinate.longitude];
}

- (void)resolveLocation:(CLLocation *)location completion:(LSAddressCompletion)completion {
    NSString *key = [LSAddressResolver gridKeyForLatitude:location.coordinate.latitude
                                                longitude:location.coordinate.longitude];
    const NSTimeInterval now = [[NSDate date] timeIntervalSince1970];
    NSString *cachedAddress = nil;
    BOOL shouldStart = NO;
    LSAddressCompletion copied = [completion copy];

    @synchronized(self) {
        NSDictionary *entry = self.cache[key];
        if (entry != nil && now - [entry[@"ts"] doubleValue] < LSAddressCacheTTL) {
            cachedAddress = entry[@"address"];
        } else {
            NSMutableArray<LSAddressCompletion> *waiters = self.pending[key];
            if (waiters != nil) {
                [waiters addObject:copied];
                return;
            }
            NSNumber *failed = self.failedAt[key];
            if (failed != nil && now - failed.doubleValue < LSAddressFailureInterval) {
                // Recently failed: fail fast.
            } else if (self.hasRequested && now - self.lastRequestAt < LSAddressMinimumRequestInterval) {
                // Token bucket empty: fail fast.
            } else {
                self.hasRequested = YES;
                self.lastRequestAt = now;
                self.pending[key] = [NSMutableArray arrayWithObject:copied];
                shouldStart = YES;
            }
        }
    }

    if (cachedAddress != nil) {
        dispatch_async(dispatch_get_main_queue(), ^{
            completion(cachedAddress);
        });
        return;
    }
    if (!shouldStart) {
        dispatch_async(dispatch_get_main_queue(), ^{
            completion(nil);
        });
        return;
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        [self startRequestForLocation:location key:key];
    });
}

- (void)startRequestForLocation:(CLLocation *)location key:(NSString *)key {
    __weak typeof(self) weakSelf = self;
    LSAddressOnceGate *gate = [[LSAddressOnceGate alloc] init];
    void (^finish)(NSString * _Nullable) = ^(NSString * _Nullable raw) {
        if (![gate tryFinish]) return;
        NSString *trimmed = [raw stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        NSString *address = trimmed.length > 0 ? trimmed : nil;
        [weakSelf completeKey:key address:address];
    };

    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(LSAddressRequestTimeout * NSEC_PER_SEC)),
                   dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        finish(nil);
    });

#if TARGET_OS_IPHONE && __IPHONE_OS_VERSION_MAX_ALLOWED >= 260000
    if (@available(iOS 26.0, *)) {
        MKReverseGeocodingRequest *request = [[MKReverseGeocodingRequest alloc] initWithLocation:location];
        if (request == nil) {
            finish(nil);
            return;
        }
        request.preferredLocale = [NSLocale localeWithLocaleIdentifier:@"zh_CN"];
        [request getMapItemsWithCompletionHandler:^(NSArray<MKMapItem *> * _Nullable mapItems, NSError * _Nullable error) {
            MKMapItem *item = mapItems.firstObject;
            NSString *text = item.address.fullAddress ?: item.address.shortAddress;
            finish(text);
        }];
        return;
    }
#endif

    CLGeocoder *geocoder = [[CLGeocoder alloc] init];
    [geocoder reverseGeocodeLocation:location
                     preferredLocale:[NSLocale localeWithLocaleIdentifier:@"zh_CN"]
                   completionHandler:^(NSArray<CLPlacemark *> * _Nullable placemarks, NSError * _Nullable error) {
        CLPlacemark *mark = placemarks.firstObject;
        if (mark == nil) {
            finish(nil);
            return;
        }
        NSArray<NSString *> *parts = @[mark.administrativeArea ?: @"",
                                       mark.locality ?: @"",
                                       mark.subLocality ?: @"",
                                       mark.name ?: @""];
        NSMutableArray<NSString *> *unique = [NSMutableArray array];
        for (NSString *part in parts) {
            if (part.length > 0 && ![unique containsObject:part]) {
                [unique addObject:part];
            }
        }
        finish(unique.count > 0 ? [unique componentsJoinedByString:@""] : nil);
    }];
}

- (void)completeKey:(NSString *)key address:(nullable NSString *)address {
    NSArray<LSAddressCompletion> *callbacks = nil;
    const NSTimeInterval now = [[NSDate date] timeIntervalSince1970];
    @synchronized(self) {
        callbacks = [self.pending[key] copy] ?: @[];
        [self.pending removeObjectForKey:key];
        if (address != nil) {
            self.cache[key] = @{@"address": address, @"ts": @(now)};
            [self.failedAt removeObjectForKey:key];
        } else {
            self.failedAt[key] = @(now);
        }
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        for (LSAddressCompletion callback in callbacks) {
            callback(address);
        }
    });
}

@end
