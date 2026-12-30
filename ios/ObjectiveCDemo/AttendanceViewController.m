#import "AttendanceViewController.h"
#import <CoreLocation/CoreLocation.h>
#import "AttendanceLogStore.h"
#import "AttendanceMiniMapView.h"
#import "AttendancePunchButton.h"
#import "AttendanceService.h"
#import "AttendanceTheme.h"

@interface AttendanceViewController () <CLLocationManagerDelegate>
@property (nonatomic, strong) CLLocationManager *locationManager;
@property (nonatomic, strong) CLGeocoder *geocoder;
@property (nonatomic, strong) LSAttendanceLogStore *logStore;

@property (nonatomic, strong) UIScrollView *scrollView;
@property (nonatomic, strong) UIView *headerView;
@property (nonatomic, strong) CAGradientLayer *headerGradient;
@property (nonatomic, strong) UILabel *subtitleLabel;
@property (nonatomic, strong) UILabel *statusLabel;
@property (nonatomic, strong) AttendancePunchButton *punchButton;
@property (nonatomic, strong) UIView *sheetView;

@property (nonatomic, strong) UILabel *officeBadgeLabel;
@property (nonatomic, strong) UILabel *officeNameLabel;
@property (nonatomic, strong) UILabel *officeCoordsLabel;
@property (nonatomic, strong) AttendanceMiniMapView *miniMapView;
@property (nonatomic, strong) UILabel *mapRadiusLabel;
@property (nonatomic, strong) UILabel *mapDistanceLabel;
@property (nonatomic, strong) UILabel *distanceValueLabel;
@property (nonatomic, strong) UILabel *distanceBadgeLabel;
@property (nonatomic, strong) UIView *progressTrack;
@property (nonatomic, strong) UIView *progressFill;
@property (nonatomic, strong) NSLayoutConstraint *progressFillWidthConstraint;
@property (nonatomic, strong) UILabel *addressLabel;
@property (nonatomic, strong) UIStackView *recordsStack;
@property (nonatomic, strong) UILabel *recordCountLabel;
@property (nonatomic, strong) UILabel *rawLogLabel;
@property (nonatomic, strong) UIView *settingsCard;
@property (nonatomic, strong) UIButton *settingsToggleButton;
@property (nonatomic, strong) UITextField *officeNameField;
@property (nonatomic, strong) UITextField *officeLatField;
@property (nonatomic, strong) UITextField *officeLonField;
@property (nonatomic, strong) UITextField *radiusField;
@property (nonatomic, strong) UITextField *userIdField;
@property (nonatomic, strong) UISwitch *useCurrentSwitch;

@property (nonatomic, strong) NSMutableArray<LSAttendanceResult *> *records;
@property (nonatomic, strong) NSDateFormatter *clockFormatter;
@property (nonatomic, strong) NSDateFormatter *dateFormatter;
@property (nonatomic, strong) NSISO8601DateFormatter *isoFormatter;
@property (nonatomic, strong) NSTimer *clockTimer;

@property (nonatomic, assign) CLLocationCoordinate2D officeCoordinate;
@property (nonatomic, assign) double radiusMeters;
@property (nonatomic, copy) NSString *officeName;
@property (nonatomic, copy) NSString *userId;
@property (nonatomic, assign) BOOL useCurrentAsOffice;
@property (nonatomic, assign) BOOL hasLastLocation;
@property (nonatomic, assign) CLLocationCoordinate2D lastLocation;
@property (nonatomic, assign) BOOL isPunching;
@property (nonatomic, copy) NSString *punchState;
@end

@implementation AttendanceViewController

- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = LSBackgroundColor();
    self.records = [NSMutableArray array];
    self.punchState = @"idle";
    [self setupFormatters];
    [self loadSettings];
    [self setupLocation];
    self.logStore = [[LSAttendanceLogStore alloc] init];
    [self buildUI];
    [self refreshAllUI];

    self.clockTimer = [NSTimer scheduledTimerWithTimeInterval:1.0
                                                       target:self
                                                     selector:@selector(clockTick)
                                                     userInfo:nil
                                                      repeats:YES];
}

- (void)dealloc {
    [self.clockTimer invalidate];
}

- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    self.headerGradient.frame = self.headerView.bounds;
    [self refreshProgressBar];
}

#pragma mark - Formatters & settings

- (void)setupFormatters {
    self.clockFormatter = [[NSDateFormatter alloc] init];
    self.clockFormatter.locale = [NSLocale localeWithLocaleIdentifier:@"zh_CN"];
    self.clockFormatter.dateFormat = @"HH:mm";

    self.dateFormatter = [[NSDateFormatter alloc] init];
    self.dateFormatter.locale = [NSLocale localeWithLocaleIdentifier:@"zh_CN"];
    self.dateFormatter.dateFormat = @"M月d日 EEEE";

    self.isoFormatter = [[NSISO8601DateFormatter alloc] init];
    self.isoFormatter.formatOptions = NSISO8601DateFormatWithInternetDateTime;
    self.isoFormatter.timeZone = [NSTimeZone localTimeZone];
}

- (void)loadSettings {
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    self.officeName = [defaults stringForKey:@"ls_office_name"] ?: @"Hefei HQ";
    double lat = [defaults objectForKey:@"ls_office_lat"] ? [defaults doubleForKey:@"ls_office_lat"] : 31.8206;
    double lon = [defaults objectForKey:@"ls_office_lon"] ? [defaults doubleForKey:@"ls_office_lon"] : 117.2272;
    double radius = [defaults objectForKey:@"ls_radius_m"] ? [defaults doubleForKey:@"ls_radius_m"] : 50.0;
    self.officeCoordinate = CLLocationCoordinate2DMake(lat, lon);
    self.radiusMeters = radius;
    self.userId = [defaults stringForKey:@"ls_user_id"] ?: @"U1001";
}

- (void)saveSettings {
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    [defaults setObject:self.officeName forKey:@"ls_office_name"];
    [defaults setDouble:self.officeCoordinate.latitude forKey:@"ls_office_lat"];
    [defaults setDouble:self.officeCoordinate.longitude forKey:@"ls_office_lon"];
    [defaults setDouble:self.radiusMeters forKey:@"ls_radius_m"];
    [defaults setObject:self.userId forKey:@"ls_user_id"];
}

#pragma mark - Location

- (void)setupLocation {
    self.locationManager = [[CLLocationManager alloc] init];
    self.locationManager.delegate = self;
    self.locationManager.desiredAccuracy = kCLLocationAccuracyBest;
    self.geocoder = [[CLGeocoder alloc] init];
}

- (void)locationManagerDidChangeAuthorization:(CLLocationManager *)manager {
    // iOS 14+ 授权变化回调；用户点击打卡时会再次检查授权状态。
}

- (void)locationManager:(CLLocationManager *)manager didFailWithError:(NSError *)error {
    dispatch_async(dispatch_get_main_queue(), ^{
        self.isPunching = NO;
        self.punchState = @"error";
        self.statusLabel.text = @"定位失败，请检查定位权限或到开阔处重试";
        [self updatePunchButton];
    });
}

- (void)locationManager:(CLLocationManager *)manager didUpdateLocations:(NSArray<CLLocation *> *)locations {
    CLLocation *location = locations.lastObject;
    if (location == nil) {
        return;
    }
    [self.geocoder cancelGeocode];
    self.geocoder = [[CLGeocoder alloc] init];
    __weak typeof(self) weakSelf = self;
    [self.geocoder reverseGeocodeLocation:location
                          preferredLocale:[NSLocale localeWithLocaleIdentifier:@"zh_CN"]
                        completionHandler:^(NSArray<CLPlacemark *> * _Nullable placemarks, NSError * _Nullable error) {
        NSString *address = [weakSelf addressFromPlacemark:placemarks.firstObject];
        dispatch_async(dispatch_get_main_queue(), ^{
            [weakSelf performPunchWithLocation:location address:address];
        });
    }];
}

- (nullable NSString *)addressFromPlacemark:(nullable CLPlacemark *)placemark {
    if (placemark == nil) return nil;
    NSArray<NSString *> *parts = @[placemark.administrativeArea ?: @"",
                                   placemark.locality ?: @"",
                                   placemark.subLocality ?: @"",
                                   placemark.name ?: @""];
    NSMutableArray<NSString *> *unique = [NSMutableArray array];
    for (NSString *part in parts) {
        if (part.length > 0 && ![unique containsObject:part]) {
            [unique addObject:part];
        }
    }
    return unique.count > 0 ? [unique componentsJoinedByString:@""] : nil;
}

- (void)punchTapped {
    if (self.isPunching) return;

    NSDictionary<NSString *, NSString *> *env = NSProcessInfo.processInfo.environment;
    if (env[@"ATTENDANCE_MOCK_LAT"] != nil && env[@"ATTENDANCE_MOCK_LON"] != nil) {
        double lat = env[@"ATTENDANCE_MOCK_LAT"].doubleValue;
        double lon = env[@"ATTENDANCE_MOCK_LON"].doubleValue;
        double accuracy = env[@"ATTENDANCE_MOCK_ACCURACY"] != nil
            ? env[@"ATTENDANCE_MOCK_ACCURACY"].doubleValue : 5.0;
        CLLocation *mock = [[CLLocation alloc] initWithCoordinate:CLLocationCoordinate2DMake(lat, lon)
                                                         altitude:0
                                               horizontalAccuracy:accuracy
                                                 verticalAccuracy:accuracy
                                                        timestamp:[NSDate date]];
        [self performPunchWithLocation:mock address:env[@"ATTENDANCE_MOCK_ADDRESS"]];
        return;
    }

    CLAuthorizationStatus status = self.locationManager.authorizationStatus;
    if (status == kCLAuthorizationStatusDenied || status == kCLAuthorizationStatusRestricted) {
        self.punchState = @"error";
        self.statusLabel.text = @"定位权限被拒绝，请允许访问位置";
        [self updatePunchButton];
        return;
    }
    if (status == kCLAuthorizationStatusNotDetermined) {
        [self.locationManager requestWhenInUseAuthorization];
    }
    self.isPunching = YES;
    self.punchState = @"locating";
    self.statusLabel.text = @"正在获取定位...";
    [self updatePunchButton];
    [self.locationManager requestLocation];
}

#pragma mark - Check-in

- (void)performPunchWithLocation:(CLLocation *)location address:(nullable NSString *)address {
    const CLLocationCoordinate2D position = location.coordinate;
    self.lastLocation = position;
    self.hasLastLocation = YES;

    if (self.useCurrentAsOffice) {
        self.officeCoordinate = position;
        self.useCurrentAsOffice = NO;
    }

    LSAttendanceConfig *config = [[LSAttendanceConfig alloc] initWithOffice:self.officeCoordinate
                                                               radiusMeters:self.radiusMeters
                                                                 officeName:self.officeName];
    LSAttendanceService *service = [[LSAttendanceService alloc] initWithConfig:config];
    NSDate *now = [NSDate date];
    LSAttendancePunch *punch = [[LSAttendancePunch alloc] initWithUserId:self.userId
                                                               position:position
                                                              timestamp:now.timeIntervalSince1970
                                                          timestampText:[self.isoFormatter stringFromDate:now]
                                                         accuracyMeters:MAX(1.0, location.horizontalAccuracy)
                                                            addressText:address ?: @""];
    LSAttendanceResult *result = [service checkIn:punch];
    self.isPunching = NO;
    if (result == nil) {
        self.punchState = @"error";
        self.statusLabel.text = @"打卡失败，请重试";
        [self updatePunchButton];
        return;
    }

    self.addressLabel.text = [NSString stringWithFormat:@"定位地址：%@", result.address];
    self.distanceValueLabel.text = [self formatMeters:result.distanceMeters];
    self.mapDistanceLabel.text = [NSString stringWithFormat:@"当前距办公点 %@", [self formatMeters:result.distanceMeters]];
    self.mapRadiusLabel.text = [NSString stringWithFormat:@"范围 %.0f m", result.radiusMeters];

    [self.records insertObject:result atIndex:0];
    NSString *line = result.plainText;
    NSError *logError = nil;
    if (![self.logStore appendLine:line error:&logError]) {
        NSLog(@"attendance.log write failed: %@", logError);
    }
    [self refreshRecordsUI];

    if (result.success) {
        self.punchState = @"success";
        self.statusLabel.text = [NSString stringWithFormat:@"✓ 打卡成功 · %@",
                                 [self.clockFormatter stringFromDate:now]];
    } else if ([result.status isEqualToString:@"OUTSIDE"]) {
        self.punchState = @"outside";
        self.statusLabel.text = @"不在考勤范围，请靠近办公地点";
    } else if ([result.status isEqualToString:@"INVALID_MEASUREMENT"]) {
        self.punchState = @"error";
        self.statusLabel.text = @"定位质量不足，未打卡成功";
    } else {
        self.punchState = @"error";
        self.statusLabel.text = [NSString stringWithFormat:@"打卡失败：%@", result.status];
    }
    [self refreshOfficeUI];
    [self updatePunchButton];
    [self refreshProgressBar];
}

- (NSString *)formatMeters:(double)value {
    if (value < 100.0) {
        return [NSString stringWithFormat:@"%.1f m", value];
    }
    return [NSString stringWithFormat:@"%.0f m", value];
}

#pragma mark - UI construction

- (void)buildUI {
    self.scrollView = [[UIScrollView alloc] init];
    self.scrollView.translatesAutoresizingMaskIntoConstraints = NO;
    self.scrollView.alwaysBounceVertical = YES;
    self.scrollView.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
    [self.view addSubview:self.scrollView];

    UIView *contentView = [[UIView alloc] init];
    contentView.translatesAutoresizingMaskIntoConstraints = NO;
    [self.scrollView addSubview:contentView];

    [NSLayoutConstraint activateConstraints:@[
        [self.scrollView.topAnchor constraintEqualToAnchor:self.view.topAnchor],
        [self.scrollView.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor],
        [self.scrollView.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor],
        [self.scrollView.bottomAnchor constraintEqualToAnchor:self.view.bottomAnchor],
        [contentView.topAnchor constraintEqualToAnchor:self.scrollView.contentLayoutGuide.topAnchor],
        [contentView.leadingAnchor constraintEqualToAnchor:self.scrollView.contentLayoutGuide.leadingAnchor],
        [contentView.trailingAnchor constraintEqualToAnchor:self.scrollView.contentLayoutGuide.trailingAnchor],
        [contentView.bottomAnchor constraintEqualToAnchor:self.scrollView.contentLayoutGuide.bottomAnchor],
        [contentView.widthAnchor constraintEqualToAnchor:self.scrollView.frameLayoutGuide.widthAnchor]
    ]];

    [self buildHeaderInContentView:contentView];
    [self buildSheetInContentView:contentView];
}

- (void)buildHeaderInContentView:(UIView *)contentView {
    self.headerView = [[UIView alloc] init];
    self.headerView.translatesAutoresizingMaskIntoConstraints = NO;
    [contentView addSubview:self.headerView];

    self.headerGradient = [CAGradientLayer layer];
    self.headerGradient.colors = @[(id)LSColorHex(0x0B5FFF).CGColor, (id)LSColorHex(0x5AB6FF).CGColor];
    self.headerGradient.startPoint = CGPointMake(0, 0);
    self.headerGradient.endPoint = CGPointMake(1, 1);
    [self.headerView.layer insertSublayer:self.headerGradient atIndex:0];

    UILabel *titleLabel = [self labelWithText:@"考勤打卡"
                                         font:[UIFont systemFontOfSize:20 weight:UIFontWeightSemibold]
                                        color:UIColor.whiteColor];
    titleLabel.translatesAutoresizingMaskIntoConstraints = NO;
    [self.headerView addSubview:titleLabel];

    UIButton *settingsButton = [UIButton buttonWithType:UIButtonTypeSystem];
    [settingsButton setTitle:@"设置" forState:UIControlStateNormal];
    [settingsButton setTitleColor:UIColor.whiteColor forState:UIControlStateNormal];
    settingsButton.titleLabel.font = [UIFont systemFontOfSize:14 weight:UIFontWeightMedium];
    settingsButton.backgroundColor = [UIColor.whiteColor colorWithAlphaComponent:0.18];
    settingsButton.layer.cornerRadius = 15;
    settingsButton.translatesAutoresizingMaskIntoConstraints = NO;
    [settingsButton addTarget:self action:@selector(toggleSettings) forControlEvents:UIControlEventTouchUpInside];
    [self.headerView addSubview:settingsButton];
    self.settingsToggleButton = settingsButton;

    self.subtitleLabel = [self labelWithText:@"" font:[UIFont systemFontOfSize:13] color:[UIColor.whiteColor colorWithAlphaComponent:0.88]];
    self.subtitleLabel.translatesAutoresizingMaskIntoConstraints = NO;
    [self.headerView addSubview:self.subtitleLabel];

    self.punchButton = [[AttendancePunchButton alloc] initWithFrame:CGRectZero];
    self.punchButton.translatesAutoresizingMaskIntoConstraints = NO;
    [self.punchButton addTarget:self action:@selector(punchTapped) forControlEvents:UIControlEventTouchUpInside];
    [self.headerView addSubview:self.punchButton];

    self.statusLabel = [self labelWithText:@"点击按钮开始定位打卡"
                                      font:[UIFont systemFontOfSize:13 weight:UIFontWeightMedium]
                                     color:[UIColor.whiteColor colorWithAlphaComponent:0.92]];
    self.statusLabel.textAlignment = NSTextAlignmentCenter;
    self.statusLabel.backgroundColor = [UIColor.blackColor colorWithAlphaComponent:0.14];
    self.statusLabel.layer.cornerRadius = 16;
    self.statusLabel.clipsToBounds = YES;
    self.statusLabel.translatesAutoresizingMaskIntoConstraints = NO;
    [self.headerView addSubview:self.statusLabel];

    [NSLayoutConstraint activateConstraints:@[
        [self.headerView.topAnchor constraintEqualToAnchor:contentView.topAnchor],
        [self.headerView.leadingAnchor constraintEqualToAnchor:contentView.leadingAnchor],
        [self.headerView.trailingAnchor constraintEqualToAnchor:contentView.trailingAnchor],
        [self.headerView.heightAnchor constraintEqualToConstant:380],

        [titleLabel.topAnchor constraintEqualToAnchor:self.headerView.topAnchor constant:58],
        [titleLabel.leadingAnchor constraintEqualToAnchor:self.headerView.leadingAnchor constant:20],
        [settingsButton.centerYAnchor constraintEqualToAnchor:titleLabel.centerYAnchor],
        [settingsButton.trailingAnchor constraintEqualToAnchor:self.headerView.trailingAnchor constant:-20],
        [settingsButton.widthAnchor constraintEqualToConstant:64],
        [settingsButton.heightAnchor constraintEqualToConstant:30],

        [self.subtitleLabel.topAnchor constraintEqualToAnchor:titleLabel.bottomAnchor constant:8],
        [self.subtitleLabel.leadingAnchor constraintEqualToAnchor:self.headerView.leadingAnchor constant:20],
        [self.subtitleLabel.trailingAnchor constraintEqualToAnchor:self.headerView.trailingAnchor constant:-20],

        [self.punchButton.topAnchor constraintEqualToAnchor:self.subtitleLabel.bottomAnchor constant:22],
        [self.punchButton.centerXAnchor constraintEqualToAnchor:self.headerView.centerXAnchor],
        [self.punchButton.widthAnchor constraintEqualToConstant:212],
        [self.punchButton.heightAnchor constraintEqualToConstant:212],

        [self.statusLabel.topAnchor constraintEqualToAnchor:self.punchButton.bottomAnchor constant:18],
        [self.statusLabel.centerXAnchor constraintEqualToAnchor:self.headerView.centerXAnchor],
        [self.statusLabel.heightAnchor constraintEqualToConstant:32],
        [self.statusLabel.widthAnchor constraintGreaterThanOrEqualToConstant:180],
        [self.statusLabel.widthAnchor constraintLessThanOrEqualToAnchor:self.headerView.widthAnchor constant:-40]
    ]];
}

- (void)buildSheetInContentView:(UIView *)contentView {
    self.sheetView = [[UIView alloc] init];
    self.sheetView.translatesAutoresizingMaskIntoConstraints = NO;
    self.sheetView.backgroundColor = LSBackgroundColor();
    self.sheetView.layer.cornerRadius = 26;
    [contentView addSubview:self.sheetView];

    UIStackView *stack = [[UIStackView alloc] init];
    stack.axis = UILayoutConstraintAxisVertical;
    stack.spacing = 18.0;
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    [self.sheetView addSubview:stack];

    [NSLayoutConstraint activateConstraints:@[
        [self.sheetView.topAnchor constraintEqualToAnchor:self.headerView.bottomAnchor constant:-28],
        [self.sheetView.leadingAnchor constraintEqualToAnchor:contentView.leadingAnchor constant:16],
        [self.sheetView.trailingAnchor constraintEqualToAnchor:contentView.trailingAnchor constant:-16],
        [self.sheetView.bottomAnchor constraintEqualToAnchor:contentView.bottomAnchor constant:-30],

        [stack.topAnchor constraintEqualToAnchor:self.sheetView.topAnchor constant:22],
        [stack.leadingAnchor constraintEqualToAnchor:self.sheetView.leadingAnchor constant:12],
        [stack.trailingAnchor constraintEqualToAnchor:self.sheetView.trailingAnchor constant:-12],
        [stack.bottomAnchor constraintEqualToAnchor:self.sheetView.bottomAnchor constant:-28]
    ]];

    [stack addArrangedSubview:[self buildOfficeCard]];
    [self buildRecordsSectionInStack:stack];
    [self buildRawLogInStack:stack];
    [self buildSettingsCardInStack:stack];

    UILabel *footer = [self labelWithText:@"LocationSDK · 考勤打卡 · 纯文本记录 attendance.log"
                                     font:[UIFont systemFontOfSize:11]
                                    color:LSTertiaryTextColor()];
    footer.textAlignment = NSTextAlignmentCenter;
    [stack addArrangedSubview:footer];
}

- (UIView *)buildOfficeCard {
    UIView *card = [[UIView alloc] init];
    card.backgroundColor = UIColor.whiteColor;
    card.layer.cornerRadius = 18;
    card.translatesAutoresizingMaskIntoConstraints = NO;

    UIStackView *stack = [[UIStackView alloc] init];
    stack.axis = UILayoutConstraintAxisVertical;
    stack.spacing = 12.0;
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    [card addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.topAnchor constraintEqualToAnchor:card.topAnchor constant:16],
        [stack.leadingAnchor constraintEqualToAnchor:card.leadingAnchor constant:16],
        [stack.trailingAnchor constraintEqualToAnchor:card.trailingAnchor constant:-16],
        [stack.bottomAnchor constraintEqualToAnchor:card.bottomAnchor constant:-16]
    ]];

    UIStackView *topRow = [[UIStackView alloc] init];
    topRow.axis = UILayoutConstraintAxisHorizontal;
    topRow.alignment = UIStackViewAlignmentCenter;
    UILabel *caption = [self labelWithText:@"办公地点" font:[UIFont systemFontOfSize:13] color:LSSecondaryTextColor()];
    self.officeBadgeLabel = [self pillLabelWithText:@"待定位" color:LSPrimaryColor() background:LSColorHex(0xE8F3FF)];
    [topRow addArrangedSubview:caption];
    [topRow addArrangedSubview:[[UIView alloc] init]];
    [topRow addArrangedSubview:self.officeBadgeLabel];
    [stack addArrangedSubview:topRow];

    self.officeNameLabel = [self labelWithText:@"" font:[UIFont systemFontOfSize:18 weight:UIFontWeightSemibold] color:LSStrongTextColor()];
    [stack addArrangedSubview:self.officeNameLabel];
    self.officeCoordsLabel = [self labelWithText:@"" font:[UIFont monospacedSystemFontOfSize:12 weight:UIFontWeightRegular] color:LSSecondaryTextColor()];
    [stack addArrangedSubview:self.officeCoordsLabel];

    UIView *mapContainer = [[UIView alloc] init];
    mapContainer.translatesAutoresizingMaskIntoConstraints = NO;
    self.miniMapView = [[AttendanceMiniMapView alloc] initWithFrame:CGRectZero];
    self.miniMapView.translatesAutoresizingMaskIntoConstraints = NO;
    [mapContainer addSubview:self.miniMapView];
    self.mapRadiusLabel = [self mapChipWithText:@""];
    self.mapDistanceLabel = [self mapChipWithText:@""];
    UILabel *mapTitleChip = [self mapChipWithText:@"定位示意"];
    [mapContainer addSubview:mapTitleChip];
    [mapContainer addSubview:self.mapRadiusLabel];
    [mapContainer addSubview:self.mapDistanceLabel];
    [NSLayoutConstraint activateConstraints:@[
        [mapContainer.heightAnchor constraintEqualToConstant:170],
        [self.miniMapView.topAnchor constraintEqualToAnchor:mapContainer.topAnchor],
        [self.miniMapView.leadingAnchor constraintEqualToAnchor:mapContainer.leadingAnchor],
        [self.miniMapView.trailingAnchor constraintEqualToAnchor:mapContainer.trailingAnchor],
        [self.miniMapView.bottomAnchor constraintEqualToAnchor:mapContainer.bottomAnchor],

        [mapTitleChip.topAnchor constraintEqualToAnchor:mapContainer.topAnchor constant:10],
        [mapTitleChip.leadingAnchor constraintEqualToAnchor:mapContainer.leadingAnchor constant:10],
        [self.mapRadiusLabel.centerYAnchor constraintEqualToAnchor:mapTitleChip.centerYAnchor],
        [self.mapRadiusLabel.trailingAnchor constraintEqualToAnchor:mapContainer.trailingAnchor constant:-10],
        [self.mapDistanceLabel.trailingAnchor constraintEqualToAnchor:mapContainer.trailingAnchor constant:-10],
        [self.mapDistanceLabel.bottomAnchor constraintEqualToAnchor:mapContainer.bottomAnchor constant:-10]
    ]];
    [stack addArrangedSubview:mapContainer];

    UIStackView *distanceRow = [[UIStackView alloc] init];
    distanceRow.axis = UILayoutConstraintAxisHorizontal;
    distanceRow.alignment = UIStackViewAlignmentBottom;
    UIStackView *distanceLeft = [[UIStackView alloc] init];
    distanceLeft.axis = UILayoutConstraintAxisVertical;
    distanceLeft.spacing = 2.0;
    UILabel *distanceCaption = [self labelWithText:@"当前距办公点" font:[UIFont systemFontOfSize:13] color:LSSecondaryTextColor()];
    self.distanceValueLabel = [self labelWithText:@"-- m" font:[UIFont systemFontOfSize:30 weight:UIFontWeightBold] color:LSWarningColor()];
    [distanceLeft addArrangedSubview:distanceCaption];
    [distanceLeft addArrangedSubview:self.distanceValueLabel];
    self.distanceBadgeLabel = [self pillLabelWithText:@"等待定位" color:LSSecondaryTextColor() background:LSCardColor()];
    [distanceRow addArrangedSubview:distanceLeft];
    [distanceRow addArrangedSubview:[[UIView alloc] init]];
    [distanceRow addArrangedSubview:self.distanceBadgeLabel];
    [stack addArrangedSubview:distanceRow];

    self.progressTrack = [[UIView alloc] init];
    self.progressTrack.backgroundColor = LSDividerColor();
    self.progressTrack.layer.cornerRadius = 3;
    self.progressTrack.translatesAutoresizingMaskIntoConstraints = NO;
    self.progressFill = [[UIView alloc] init];
    self.progressFill.backgroundColor = LSWarningColor();
    self.progressFill.layer.cornerRadius = 3;
    self.progressFill.translatesAutoresizingMaskIntoConstraints = NO;
    [self.progressTrack addSubview:self.progressFill];
    self.progressFillWidthConstraint = [self.progressFill.widthAnchor constraintEqualToConstant:8];
    [NSLayoutConstraint activateConstraints:@[
        [self.progressTrack.heightAnchor constraintEqualToConstant:6],
        [self.progressFill.leadingAnchor constraintEqualToAnchor:self.progressTrack.leadingAnchor],
        [self.progressFill.topAnchor constraintEqualToAnchor:self.progressTrack.topAnchor],
        [self.progressFill.bottomAnchor constraintEqualToAnchor:self.progressTrack.bottomAnchor],
        self.progressFillWidthConstraint
    ]];
    [stack addArrangedSubview:self.progressTrack];

    self.addressLabel = [self labelWithText:@"定位地址：等待定位" font:[UIFont systemFontOfSize:13] color:LSSecondaryTextColor()];
    self.addressLabel.numberOfLines = 2;
    [stack addArrangedSubview:self.addressLabel];

    UIStackView *actions = [[UIStackView alloc] init];
    actions.axis = UILayoutConstraintAxisHorizontal;
    UIButton *useLastButton = [self linkButtonWithTitle:@"将上次定位设为办公地点" action:@selector(useLastLocationAsOffice)];
    UIButton *editRangeButton = [self linkButtonWithTitle:@"修改范围 x" action:@selector(toggleSettings)];
    [actions addArrangedSubview:useLastButton];
    [actions addArrangedSubview:[[UIView alloc] init]];
    [actions addArrangedSubview:editRangeButton];
    [stack addArrangedSubview:actions];

    return card;
}

- (void)buildRecordsSectionInStack:(UIStackView *)stack {
    UIStackView *header = [[UIStackView alloc] init];
    header.axis = UILayoutConstraintAxisHorizontal;
    header.alignment = UIStackViewAlignmentCenter;
    UILabel *title = [self labelWithText:@"打卡记录" font:[UIFont systemFontOfSize:17 weight:UIFontWeightSemibold] color:LSStrongTextColor()];
    self.recordCountLabel = [self labelWithText:@"0 条" font:[UIFont systemFontOfSize:13] color:LSSecondaryTextColor()];
    [header addArrangedSubview:title];
    [header addArrangedSubview:[[UIView alloc] init]];
    [header addArrangedSubview:self.recordCountLabel];
    [stack addArrangedSubview:header];

    self.recordsStack = [[UIStackView alloc] init];
    self.recordsStack.axis = UILayoutConstraintAxisVertical;
    self.recordsStack.spacing = 10.0;
    [stack addArrangedSubview:self.recordsStack];
}

- (void)buildRawLogInStack:(UIStackView *)stack {
    UILabel *title = [self labelWithText:@"纯文本记录 · attendance.log"
                                    font:[UIFont systemFontOfSize:13 weight:UIFontWeightMedium]
                                   color:LSSecondaryTextColor()];
    [stack addArrangedSubview:title];

    UIView *card = [[UIView alloc] init];
    card.backgroundColor = LSCardColor();
    card.layer.cornerRadius = 14;
    self.rawLogLabel = [self labelWithText:@"(暂无记录)"
                                      font:[UIFont monospacedSystemFontOfSize:11 weight:UIFontWeightRegular]
                                     color:LSSecondaryTextColor()];
    self.rawLogLabel.numberOfLines = 0;
    self.rawLogLabel.translatesAutoresizingMaskIntoConstraints = NO;
    [card addSubview:self.rawLogLabel];
    [NSLayoutConstraint activateConstraints:@[
        [self.rawLogLabel.topAnchor constraintEqualToAnchor:card.topAnchor constant:12],
        [self.rawLogLabel.leadingAnchor constraintEqualToAnchor:card.leadingAnchor constant:12],
        [self.rawLogLabel.trailingAnchor constraintEqualToAnchor:card.trailingAnchor constant:-12],
        [self.rawLogLabel.bottomAnchor constraintEqualToAnchor:card.bottomAnchor constant:-12]
    ]];
    [stack addArrangedSubview:card];
}

- (void)buildSettingsCardInStack:(UIStackView *)stack {
    self.settingsCard = [[UIView alloc] init];
    self.settingsCard.backgroundColor = UIColor.whiteColor;
    self.settingsCard.layer.cornerRadius = 18;
    self.settingsCard.layer.borderColor = LSDividerColor().CGColor;
    self.settingsCard.layer.borderWidth = 1.0;
    self.settingsCard.hidden = YES;

    UIStackView *content = [[UIStackView alloc] init];
    content.axis = UILayoutConstraintAxisVertical;
    content.spacing = 12.0;
    content.translatesAutoresizingMaskIntoConstraints = NO;
    [self.settingsCard addSubview:content];
    [NSLayoutConstraint activateConstraints:@[
        [content.topAnchor constraintEqualToAnchor:self.settingsCard.topAnchor constant:16],
        [content.leadingAnchor constraintEqualToAnchor:self.settingsCard.leadingAnchor constant:16],
        [content.trailingAnchor constraintEqualToAnchor:self.settingsCard.trailingAnchor constant:-16],
        [content.bottomAnchor constraintEqualToAnchor:self.settingsCard.bottomAnchor constant:-16]
    ]];

    UIStackView *header = [[UIStackView alloc] init];
    header.axis = UILayoutConstraintAxisHorizontal;
    [header addArrangedSubview:[self labelWithText:@"考勤设置"
                                               font:[UIFont systemFontOfSize:15 weight:UIFontWeightSemibold]
                                              color:LSStrongTextColor()]];
    [header addArrangedSubview:[[UIView alloc] init]];
    UIButton *collapse = [self linkButtonWithTitle:@"收起" action:@selector(toggleSettings)];
    [header addArrangedSubview:collapse];
    [content addArrangedSubview:header];

    UILabel *desc = [self labelWithText:@"办公地点 x 米范围内打卡成功；半径 x 为配置项，修改后点击保存生效。"
                                   font:[UIFont systemFontOfSize:12]
                                  color:LSSecondaryTextColor()];
    desc.numberOfLines = 0;
    [content addArrangedSubview:desc];

    self.officeNameField = [self textFieldWithText:self.officeName];
    self.officeLatField = [self textFieldWithText:[NSString stringWithFormat:@"%.6f", self.officeCoordinate.latitude]];
    self.officeLonField = [self textFieldWithText:[NSString stringWithFormat:@"%.6f", self.officeCoordinate.longitude]];
    self.radiusField = [self textFieldWithText:[NSString stringWithFormat:@"%.1f", self.radiusMeters]];
    self.userIdField = [self textFieldWithText:self.userId];

    [content addArrangedSubview:[self fieldRowWithTitle:@"办公名称" field:self.officeNameField]];
    [content addArrangedSubview:[self fieldRowWithTitle:@"办公纬度" field:self.officeLatField]];
    [content addArrangedSubview:[self fieldRowWithTitle:@"办公经度" field:self.officeLonField]];
    [content addArrangedSubview:[self fieldRowWithTitle:@"范围 x(米)" field:self.radiusField]];
    [content addArrangedSubview:[self fieldRowWithTitle:@"用户编号" field:self.userIdField]];

    self.useCurrentSwitch = [[UISwitch alloc] init];
    self.useCurrentSwitch.onTintColor = LSPrimaryColor();
    [content addArrangedSubview:[self fieldRowWithTitle:@"以本次定位作为办公地点" field:self.useCurrentSwitch]];

    UIButton *save = [UIButton buttonWithType:UIButtonTypeSystem];
    [save setTitle:@"保存设置" forState:UIControlStateNormal];
    [save setTitleColor:UIColor.whiteColor forState:UIControlStateNormal];
    save.titleLabel.font = [UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];
    save.backgroundColor = LSPrimaryColor();
    save.layer.cornerRadius = 12;
    save.translatesAutoresizingMaskIntoConstraints = NO;
    [save.heightAnchor constraintEqualToConstant:46].active = YES;
    [save addTarget:self action:@selector(saveSettingsFromFields) forControlEvents:UIControlEventTouchUpInside];
    [content addArrangedSubview:save];

    [stack addArrangedSubview:self.settingsCard];
}

#pragma mark - UI helpers

- (UILabel *)labelWithText:(NSString *)text font:(UIFont *)font color:(UIColor *)color {
    UILabel *label = [[UILabel alloc] init];
    label.text = text;
    label.font = font;
    label.textColor = color;
    return label;
}

- (UILabel *)pillLabelWithText:(NSString *)text color:(UIColor *)color background:(UIColor *)background {
    UILabel *label = [self labelWithText:[NSString stringWithFormat:@"  %@  ", text]
                                    font:[UIFont systemFontOfSize:12 weight:UIFontWeightMedium]
                                   color:color];
    label.backgroundColor = background;
    label.layer.cornerRadius = 10;
    label.clipsToBounds = YES;
    label.textAlignment = NSTextAlignmentCenter;
    [label.heightAnchor constraintEqualToConstant:22].active = YES;
    return label;
}

- (UILabel *)mapChipWithText:(NSString *)text {
    UILabel *label = [self labelWithText:[NSString stringWithFormat:@" %@ ", text]
                                    font:[UIFont systemFontOfSize:11 weight:UIFontWeightMedium]
                                   color:LSStrongTextColor()];
    label.backgroundColor = [UIColor.whiteColor colorWithAlphaComponent:0.86];
    label.layer.cornerRadius = 10;
    label.clipsToBounds = YES;
    label.translatesAutoresizingMaskIntoConstraints = NO;
    [label.heightAnchor constraintEqualToConstant:22].active = YES;
    return label;
}

- (UIButton *)linkButtonWithTitle:(NSString *)title action:(SEL)action {
    UIButton *button = [UIButton buttonWithType:UIButtonTypeSystem];
    [button setTitle:title forState:UIControlStateNormal];
    [button setTitleColor:LSPrimaryColor() forState:UIControlStateNormal];
    button.titleLabel.font = [UIFont systemFontOfSize:13 weight:UIFontWeightMedium];
    [button addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    return button;
}

- (UITextField *)textFieldWithText:(NSString *)text {
    UITextField *field = [[UITextField alloc] init];
    field.text = text;
    field.font = [UIFont systemFontOfSize:13];
    field.textColor = LSStrongTextColor();
    field.textAlignment = NSTextAlignmentRight;
    field.borderStyle = UITextBorderStyleRoundedRect;
    field.autocorrectionType = UITextAutocorrectionTypeNo;
    field.autocapitalizationType = UITextAutocapitalizationTypeNone;
    field.translatesAutoresizingMaskIntoConstraints = NO;
    [field.widthAnchor constraintEqualToConstant:150].active = YES;
    [field.heightAnchor constraintEqualToConstant:32].active = YES;
    return field;
}

- (UIView *)fieldRowWithTitle:(NSString *)title field:(UIView *)field {
    UIStackView *row = [[UIStackView alloc] init];
    row.axis = UILayoutConstraintAxisHorizontal;
    row.alignment = UIStackViewAlignmentCenter;
    [row addArrangedSubview:[self labelWithText:title font:[UIFont systemFontOfSize:13] color:LSSecondaryTextColor()]];
    [row addArrangedSubview:[[UIView alloc] init]];
    [row addArrangedSubview:field];
    return row;
}

#pragma mark - UI refresh

- (void)clockTick {
    [self refreshHeaderText];
    [self updatePunchButton];
}

- (void)refreshAllUI {
    [self refreshHeaderText];
    [self refreshOfficeUI];
    [self refreshRecordsUI];
    self.rawLogLabel.text = [self.logStore recentTextWithLimit:4];
    self.addressLabel.text = @"定位地址：等待定位";
    [self updatePunchButton];
    [self refreshProgressBar];
    [self updateMiniMap];
}

- (void)refreshHeaderText {
    self.subtitleLabel.text = [NSString stringWithFormat:@"%@ · %@ · %@",
                               [self.dateFormatter stringFromDate:[NSDate date]], self.userId, self.officeName];
}

- (void)refreshOfficeUI {
    self.officeNameLabel.text = self.officeName;
    self.officeCoordsLabel.text = [NSString stringWithFormat:@"%.6f, %.6f",
                                   self.officeCoordinate.latitude, self.officeCoordinate.longitude];
    self.mapRadiusLabel.text = [NSString stringWithFormat:@"范围 %.0f m", self.radiusMeters];
    self.settingsCard.hidden = self.settingsToggleButton.selected ? NO : YES;
    [self updateMiniMap];
}

- (void)updateMiniMap {
    CLLocationCoordinate2D user = self.hasLastLocation ? self.lastLocation : CLLocationCoordinate2DMake(0, 0);
    [self.miniMapView updateOffice:self.officeCoordinate
                      radiusMeters:self.radiusMeters
                   userCoordinate:user
                           hasUser:self.hasLastLocation];
}

- (void)refreshRecordsUI {
    self.recordCountLabel.text = [NSString stringWithFormat:@"%lu 条", (unsigned long)self.records.count];
    while (self.recordsStack.arrangedSubviews.count > 0) {
        UIView *view = self.recordsStack.arrangedSubviews.firstObject;
        [self.recordsStack removeArrangedSubview:view];
        [view removeFromSuperview];
    }
    NSUInteger count = MIN(self.records.count, 5);
    for (NSUInteger i = 0; i < count; ++i) {
        [self.recordsStack addArrangedSubview:[self recordCardWithResult:self.records[i]]];
    }
    self.rawLogLabel.text = [self.logStore recentTextWithLimit:4];
}

- (UIView *)recordCardWithResult:(LSAttendanceResult *)result {
    const BOOL success = result.success;
    const BOOL outside = [result.status isEqualToString:@"OUTSIDE"];
    UIColor *color = success ? LSSuccessColor() : LSWarningColor();
    NSString *statusText = success ? @"打卡成功" : (outside ? @"不在范围" : result.status);

    UIView *card = [[UIView alloc] init];
    card.backgroundColor = UIColor.whiteColor;
    card.layer.cornerRadius = 16;
    UIStackView *row = [[UIStackView alloc] init];
    row.axis = UILayoutConstraintAxisHorizontal;
    row.alignment = UIStackViewAlignmentTop;
    row.spacing = 10.0;
    row.translatesAutoresizingMaskIntoConstraints = NO;
    [card addSubview:row];
    [NSLayoutConstraint activateConstraints:@[
        [row.topAnchor constraintEqualToAnchor:card.topAnchor constant:12],
        [row.leadingAnchor constraintEqualToAnchor:card.leadingAnchor constant:12],
        [row.trailingAnchor constraintEqualToAnchor:card.trailingAnchor constant:-12],
        [row.bottomAnchor constraintEqualToAnchor:card.bottomAnchor constant:-12]
    ]];

    UILabel *icon = [self labelWithText:(success ? @"✓" : @"!") font:[UIFont systemFontOfSize:18 weight:UIFontWeightBold] color:UIColor.whiteColor];
    icon.textAlignment = NSTextAlignmentCenter;
    icon.backgroundColor = color;
    icon.layer.cornerRadius = 17;
    icon.clipsToBounds = YES;
    icon.translatesAutoresizingMaskIntoConstraints = NO;
    [NSLayoutConstraint activateConstraints:@[
        [icon.widthAnchor constraintEqualToConstant:34],
        [icon.heightAnchor constraintEqualToConstant:34]
    ]];
    [row addArrangedSubview:icon];

    UIStackView *middle = [[UIStackView alloc] init];
    middle.axis = UILayoutConstraintAxisVertical;
    middle.spacing = 3.0;
    [middle addArrangedSubview:[self labelWithText:result.timestamp font:[UIFont systemFontOfSize:12 weight:UIFontWeightMedium] color:LSStrongTextColor()]];
    [middle addArrangedSubview:[self labelWithText:[NSString stringWithFormat:@"%@ · %@", result.userId, result.officeName]
                                             font:[UIFont systemFontOfSize:12]
                                            color:LSSecondaryTextColor()]];
    UILabel *address = [self labelWithText:[NSString stringWithFormat:@"地址 %@", result.address]
                                      font:[UIFont systemFontOfSize:12]
                                     color:LSSecondaryTextColor()];
    address.numberOfLines = 2;
    [middle addArrangedSubview:address];
    [row addArrangedSubview:middle];

    UIStackView *right = [[UIStackView alloc] init];
    right.axis = UILayoutConstraintAxisVertical;
    right.alignment = UIStackViewAlignmentTrailing;
    right.spacing = 3.0;
    [right addArrangedSubview:[self labelWithText:statusText font:[UIFont systemFontOfSize:13 weight:UIFontWeightSemibold] color:color]];
    [right addArrangedSubview:[self labelWithText:[NSString stringWithFormat:@"距办公点 %.3fm", result.distanceMeters]
                                             font:[UIFont systemFontOfSize:11]
                                            color:LSSecondaryTextColor()]];
    [right addArrangedSubview:[self labelWithText:[NSString stringWithFormat:@"范围 %.3fm", result.radiusMeters]
                                             font:[UIFont systemFontOfSize:11]
                                            color:LSSecondaryTextColor()]];
    [row addArrangedSubview:right];

    return card;
}

- (void)updatePunchButton {
    NSString *hint = @"点击打卡";
    if ([self.punchState isEqualToString:@"locating"]) {
        hint = @"定位中...";
    } else if ([self.punchState isEqualToString:@"success"]) {
        hint = @"打卡成功";
    } else if ([self.punchState isEqualToString:@"outside"] || [self.punchState isEqualToString:@"error"]) {
        hint = @"重新打卡";
    }
    [self.punchButton setPunchState:self.punchState
                           timeText:[self.clockFormatter stringFromDate:[NSDate date]]
                           hintText:hint];
}

- (void)refreshProgressBar {
    LSAttendanceResult *latest = self.records.firstObject;
    double fraction = 0.0;
    BOOL inside = NO;
    if (latest != nil && self.radiusMeters > 0) {
        fraction = MIN(1.0, MAX(0.0, latest.distanceMeters / self.radiusMeters));
        inside = latest.distanceMeters <= self.radiusMeters;
    }
    const CGFloat width = CGRectGetWidth(self.progressTrack.bounds) * (CGFloat)fraction;
    self.progressFillWidthConstraint.constant = MAX(8.0, width);
    UIColor *color = latest == nil ? LSWarningColor() : (inside ? LSSuccessColor() : LSWarningColor());
    self.progressFill.backgroundColor = color;
    self.distanceValueLabel.textColor = color;
    self.distanceValueLabel.text = latest != nil ? [self formatMeters:latest.distanceMeters] : @"-- m";
    if (latest == nil) {
        self.officeBadgeLabel.text = @"  待定位  ";
        self.officeBadgeLabel.textColor = LSPrimaryColor();
        self.distanceBadgeLabel.text = @"  等待定位  ";
        self.distanceBadgeLabel.textColor = LSSecondaryTextColor();
    } else {
        self.officeBadgeLabel.text = inside ? @"  范围内  " : @"  超出范围  ";
        self.officeBadgeLabel.textColor = inside ? LSSuccessColor() : LSWarningColor();
        self.distanceBadgeLabel.text = inside ? @"  范围内  " : @"  超出范围  ";
        self.distanceBadgeLabel.textColor = inside ? LSSuccessColor() : LSWarningColor();
    }
}

#pragma mark - Actions

- (void)toggleSettings {
    self.settingsToggleButton.selected = !self.settingsToggleButton.selected;
    self.settingsCard.hidden = !self.settingsToggleButton.selected;
    [self.view setNeedsLayout];
    [self.view layoutIfNeeded];
}

- (void)useLastLocationAsOffice {
    if (!self.hasLastLocation) {
        [self showAlertWithTitle:@"提示" message:@"请先点击打卡按钮获取一次定位"];
        return;
    }
    self.officeCoordinate = self.lastLocation;
    self.officeLatField.text = [NSString stringWithFormat:@"%.6f", self.lastLocation.latitude];
    self.officeLonField.text = [NSString stringWithFormat:@"%.6f", self.lastLocation.longitude];
    self.useCurrentSwitch.on = NO;
    [self saveSettings];
    self.statusLabel.text = @"已更新办公地点，点击按钮打卡";
    [self refreshOfficeUI];
    [self updateMiniMap];
}

- (void)saveSettingsFromFields {
    double lat = self.officeLatField.text.doubleValue;
    double lon = self.officeLonField.text.doubleValue;
    double radius = self.radiusField.text.doubleValue;
    NSString *name = [self.officeNameField.text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
    NSString *userId = [self.userIdField.text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
    if (radius <= 0 || lat < -90 || lat > 90 || lon < -180 || lon > 180 || name.length == 0 || userId.length == 0) {
        [self showAlertWithTitle:@"设置无效" message:@"请检查办公名称、经纬度、范围 x(米) 和用户编号"];
        return;
    }
    self.officeCoordinate = CLLocationCoordinate2DMake(lat, lon);
    self.radiusMeters = radius;
    self.officeName = name;
    self.userId = userId;
    self.useCurrentAsOffice = self.useCurrentSwitch.on;
    [self saveSettings];
    self.settingsToggleButton.selected = NO;
    self.settingsCard.hidden = YES;
    [self refreshAllUI];
    self.statusLabel.text = @"设置已保存";
}

- (void)showAlertWithTitle:(NSString *)title message:(NSString *)message {
    UIAlertController *alert = [UIAlertController alertControllerWithTitle:title
                                                                   message:message
                                                            preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"知道了" style:UIAlertActionStyleDefault handler:nil]];
    [self presentViewController:alert animated:YES completion:nil];
}

@end