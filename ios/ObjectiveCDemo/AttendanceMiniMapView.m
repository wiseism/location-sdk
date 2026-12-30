#import "AttendanceMiniMapView.h"
#import "AttendanceTheme.h"

@interface AttendanceMiniMapView ()
@property (nonatomic, assign) CLLocationCoordinate2D office;
@property (nonatomic, assign) double radiusMeters;
@property (nonatomic, assign) CLLocationCoordinate2D userCoordinate;
@property (nonatomic, assign) BOOL hasUser;
@end

@implementation AttendanceMiniMapView

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        self.backgroundColor = LSColorHex(0xDCE9FB);
        self.layer.cornerRadius = 14.0;
        self.layer.masksToBounds = YES;
        self.contentMode = UIViewContentModeRedraw;
        _radiusMeters = 50.0;
    }
    return self;
}

- (void)updateOffice:(CLLocationCoordinate2D)office
         radiusMeters:(double)radiusMeters
      userCoordinate:(CLLocationCoordinate2D)userCoordinate
             hasUser:(BOOL)hasUser {
    self.office = office;
    self.radiusMeters = radiusMeters;
    self.userCoordinate = userCoordinate;
    self.hasUser = hasUser;
    [self setNeedsDisplay];
}

- (void)drawRect:(CGRect)rect {
    CGContextRef ctx = UIGraphicsGetCurrentContext();
    if (ctx == NULL) return;
    const CGFloat w = CGRectGetWidth(self.bounds);
    const CGFloat h = CGRectGetHeight(self.bounds);

    CGContextSetFillColorWithColor(ctx, LSColorHex(0xDCE9FB).CGColor);
    CGContextFillRect(ctx, self.bounds);

    // 城市街区色块。
    const struct { CGFloat x, y, w, h; NSUInteger color; } blocks[] = {
        {0.05, 0.08, 0.24, 0.26, 0xCDE5FF}, {0.36, 0.06, 0.28, 0.22, 0xD9E7FF},
        {0.72, 0.10, 0.22, 0.24, 0xD6F1E0}, {0.10, 0.66, 0.28, 0.24, 0xD6F1E0},
        {0.44, 0.70, 0.24, 0.20, 0xD9E7FF}, {0.74, 0.62, 0.22, 0.26, 0xCDE5FF}
    };
    for (size_t i = 0; i < sizeof(blocks) / sizeof(blocks[0]); ++i) {
        CGRect block = CGRectMake(blocks[i].x * w, blocks[i].y * h, blocks[i].w * w, blocks[i].h * h);
        UIBezierPath *path = [UIBezierPath bezierPathWithRoundedRect:block cornerRadius:6.0];
        [LSColorHex(blocks[i].color) setFill];
        [path fill];
    }

    [self drawRoadInContext:ctx points:@[[NSValue valueWithCGPoint:CGPointMake(0, h * 0.46)],
                                         [NSValue valueWithCGPoint:CGPointMake(w, h * 0.40)]]
                      width:16.0 color:LSColorHex(0xD5E2F4)];
    [self drawRoadInContext:ctx points:@[[NSValue valueWithCGPoint:CGPointMake(0, h * 0.46)],
                                         [NSValue valueWithCGPoint:CGPointMake(w, h * 0.40)]]
                      width:10.0 color:UIColor.whiteColor];
    [self drawRoadInContext:ctx points:@[[NSValue valueWithCGPoint:CGPointMake(w * 0.30, 0)],
                                         [NSValue valueWithCGPoint:CGPointMake(w * 0.34, h)]]
                      width:14.0 color:LSColorHex(0xD5E2F4)];
    [self drawRoadInContext:ctx points:@[[NSValue valueWithCGPoint:CGPointMake(w * 0.30, 0)],
                                         [NSValue valueWithCGPoint:CGPointMake(w * 0.34, h)]]
                      width:9.0 color:UIColor.whiteColor];
    [self drawRoadInContext:ctx points:@[[NSValue valueWithCGPoint:CGPointMake(w * 0.64, 0)],
                                         [NSValue valueWithCGPoint:CGPointMake(w * 0.60, h)]]
                      width:12.0 color:LSColorHex(0xF7FAFF)];
    [self drawRoadInContext:ctx points:@[[NSValue valueWithCGPoint:CGPointMake(0, h * 0.76)],
                                         [NSValue valueWithCGPoint:CGPointMake(w, h * 0.72)]]
                      width:12.0 color:LSColorHex(0xF7FAFF)];

    const CGPoint center = CGPointMake(w * 0.42, h * 0.50);
    const CGFloat radius = MIN(w, h) * 0.25;

    // 办公点范围圆。
    CGRect circleRect = CGRectMake(center.x - radius, center.y - radius, radius * 2.0, radius * 2.0);
    [[LSColorHex(0x1677FF) colorWithAlphaComponent:0.14] setFill];
    [[UIBezierPath bezierPathWithOvalInRect:circleRect] fill];
    [[LSColorHex(0x1677FF) colorWithAlphaComponent:0.75] setStroke];
    UIBezierPath *circle = [UIBezierPath bezierPathWithOvalInRect:circleRect];
    circle.lineWidth = 1.5;
    [circle stroke];

    // 办公点标记。
    [LSColorHex(0x1677FF) setFill];
    [[UIBezierPath bezierPathWithOvalInRect:CGRectMake(center.x - 6, center.y - 6, 12, 12)] fill];
    [UIColor.whiteColor setFill];
    [[UIBezierPath bezierPathWithOvalInRect:CGRectMake(center.x - 4, center.y - 4, 8, 8)] fill];

    if (!self.hasUser) return;

    // 用户点：以办公点为原点的局部 ENU 近似。
    const double dLat = self.userCoordinate.latitude - self.office.latitude;
    const double dLon = self.userCoordinate.longitude - self.office.longitude;
    const double north = dLat * 111319.49;
    const double east = dLon * 111319.49 * cos(self.office.latitude * M_PI / 180.0);
    const double radiusMeters = MAX(self.radiusMeters, 20.0);
    const double metersPerPixel = radiusMeters / (double)radius;
    CGFloat px = center.x + (CGFloat)(east / metersPerPixel);
    CGFloat py = center.y - (CGFloat)(north / metersPerPixel);
    px = MIN(MAX(px, 14.0), w - 14.0);
    py = MIN(MAX(py, 14.0), h - 14.0);
    const CGPoint userPoint = CGPointMake(px, py);
    const BOOL inside = hypot(east, north) <= radiusMeters;
    UIColor *color = inside ? LSSuccessColor() : LSWarningColor();

    // 虚线连接。
    UIBezierPath *dash = [UIBezierPath bezierPath];
    [dash moveToPoint:center];
    [dash addLineToPoint:userPoint];
    CGFloat dashPattern[2] = {4.0, 4.0};
    [dash setLineDash:dashPattern count:2 phase:0.0];
    dash.lineWidth = 1.5;
    [[color colorWithAlphaComponent:0.75] setStroke];
    [dash stroke];

    [[color colorWithAlphaComponent:0.22] setFill];
    [[UIBezierPath bezierPathWithOvalInRect:CGRectMake(px - 10, py - 10, 20, 20)] fill];
    [color setFill];
    [[UIBezierPath bezierPathWithOvalInRect:CGRectMake(px - 5, py - 5, 10, 10)] fill];
    [UIColor.whiteColor setFill];
    [[UIBezierPath bezierPathWithOvalInRect:CGRectMake(px - 4, py - 4, 8, 8)] fill];
}

- (void)drawRoadInContext:(CGContextRef)ctx
                   points:(NSArray<NSValue *> *)points
                    width:(CGFloat)width
                    color:(UIColor *)color {
    if (points.count < 2) return;
    CGContextSetStrokeColorWithColor(ctx, color.CGColor);
    CGContextSetLineWidth(ctx, width);
    CGContextSetLineCap(ctx, kCGLineCapRound);
    CGContextMoveToPoint(ctx, [points[0] CGPointValue].x, [points[0] CGPointValue].y);
    for (NSUInteger i = 1; i < points.count; ++i) {
        CGPoint point = [points[i] CGPointValue];
        CGContextAddLineToPoint(ctx, point.x, point.y);
    }
    CGContextStrokePath(ctx);
}

@end