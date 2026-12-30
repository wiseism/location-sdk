#import "AttendancePunchButton.h"
#import "AttendanceTheme.h"

@interface AttendancePunchButton ()
@property (nonatomic, copy, readwrite) NSString *punchState;
@property (nonatomic, strong) UILabel *timeLabel;
@property (nonatomic, strong) UILabel *hintLabel;
@end

@implementation AttendancePunchButton

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        _punchState = @"idle";
        self.backgroundColor = UIColor.clearColor;
        self.layer.cornerRadius = 106.0;

        _timeLabel = [[UILabel alloc] init];
        _timeLabel.font = [UIFont systemFontOfSize:40.0 weight:UIFontWeightBold];
        _timeLabel.textAlignment = NSTextAlignmentCenter;
        _timeLabel.textColor = LSPrimaryColor();
        _timeLabel.text = @"--:--";
        [self addSubview:_timeLabel];

        _hintLabel = [[UILabel alloc] init];
        _hintLabel.font = [UIFont systemFontOfSize:14.0 weight:UIFontWeightMedium];
        _hintLabel.textAlignment = NSTextAlignmentCenter;
        _hintLabel.textColor = LSSecondaryTextColor();
        _hintLabel.text = @"点击打卡";
        [self addSubview:_hintLabel];
    }
    return self;
}

- (void)layoutSubviews {
    [super layoutSubviews];
    const CGFloat w = CGRectGetWidth(self.bounds);
    const CGFloat h = CGRectGetHeight(self.bounds);
    self.timeLabel.frame = CGRectMake(0, h * 0.30, w, 48.0);
    self.hintLabel.frame = CGRectMake(0, h * 0.30 + 48.0, w, 22.0);
}

- (void)setPunchState:(NSString *)state timeText:(NSString *)timeText hintText:(NSString *)hintText {
    self.punchState = state ?: @"idle";
    self.timeLabel.text = timeText;
    self.hintLabel.text = hintText;
    UIColor *color = LSPrimaryColor();
    if ([self.punchState isEqualToString:@"success"]) {
        color = LSSuccessColor();
    } else if ([self.punchState isEqualToString:@"outside"] || [self.punchState isEqualToString:@"error"]) {
        color = LSWarningColor();
    }
    self.timeLabel.textColor = color;
    self.hintLabel.textColor = [color colorWithAlphaComponent:0.86];
    [self setNeedsDisplay];
}

- (void)setHighlighted:(BOOL)highlighted {
    [super setHighlighted:highlighted];
    self.alpha = highlighted ? 0.88 : 1.0;
}

- (void)drawRect:(CGRect)rect {
    CGContextRef ctx = UIGraphicsGetCurrentContext();
    if (ctx == NULL) return;
    const CGFloat w = CGRectGetWidth(self.bounds);
    const CGFloat h = CGRectGetHeight(self.bounds);
    const CGPoint center = CGPointMake(w / 2.0, h / 2.0);
    const CGFloat side = MIN(w, h);

    // 外圈光晕。
    [[UIColor.whiteColor colorWithAlphaComponent:0.18] setFill];
    [[UIBezierPath bezierPathWithOvalInRect:CGRectMake(center.x - side * 0.5, center.y - side * 0.5, side, side)] fill];

    // 描边环。
    [[UIColor.whiteColor colorWithAlphaComponent:0.55] setStroke];
    UIBezierPath *ring = [UIBezierPath bezierPathWithOvalInRect:CGRectMake(center.x - side * 0.462,
                                                                          center.y - side * 0.462,
                                                                          side * 0.924, side * 0.924)];
    ring.lineWidth = 2.0;
    [ring stroke];

    // 白色圆盘（直径约 164pt）。
    const CGFloat disc = side * 0.774;
    CGRect discRect = CGRectMake(center.x - disc / 2.0, center.y - disc / 2.0, disc, disc);
    CGContextSaveGState(ctx);
    CGContextSetShadowWithColor(ctx, CGSizeMake(0, 8), 14.0, [UIColor.blackColor colorWithAlphaComponent:0.16].CGColor);
    [UIColor.whiteColor setFill];
    [[UIBezierPath bezierPathWithOvalInRect:discRect] fill];
    CGContextRestoreGState(ctx);
}

@end