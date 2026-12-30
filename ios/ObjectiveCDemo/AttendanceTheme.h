#import <UIKit/UIKit.h>

static inline UIColor *LSColorHex(NSUInteger hex) {
    return [UIColor colorWithRed:((hex >> 16) & 0xFF) / 255.0
                           green:((hex >> 8) & 0xFF) / 255.0
                            blue:(hex & 0xFF) / 255.0
                           alpha:1.0];
}

static inline UIColor *LSPrimaryColor(void) { return LSColorHex(0x1677FF); }
static inline UIColor *LSBackgroundColor(void) { return LSColorHex(0xF2F5F9); }
static inline UIColor *LSCardColor(void) { return LSColorHex(0xF7F8FA); }
static inline UIColor *LSStrongTextColor(void) { return LSColorHex(0x1D2129); }
static inline UIColor *LSSecondaryTextColor(void) { return LSColorHex(0x6B7785); }
static inline UIColor *LSTertiaryTextColor(void) { return LSColorHex(0xC9CDD4); }
static inline UIColor *LSDividerColor(void) { return LSColorHex(0xE5E6EB); }
static inline UIColor *LSSuccessColor(void) { return LSColorHex(0x00B42A); }
static inline UIColor *LSWarningColor(void) { return LSColorHex(0xFF7D00); }
static inline UIColor *LSDangerColor(void) { return LSColorHex(0xF53F3F); }