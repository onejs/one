#import <UIKit/UIKit.h>

struct peach_core;

uint32_t PeachColorTraits(UITraitCollection* traits);
UIColor* PeachPlatformColor(NSString* keyword);
uint32_t PeachResolvePlatformColor(const char* keyword, size_t length, uint32_t dark,
    uint32_t traits, double rgba[4]);
double PeachBodyTextScale(UIContentSizeCategory category);
void PeachUpdatePlatformText(peach_core* core, UITraitCollection* traits);
void PeachSetWindowAppearance(UIWindow* window, NSString* style);
void PeachSetLaunchURL(NSURL* url);
NSURL* PeachLaunchURL(void);
void PeachOpenURL(NSURL* url);
extern NSNotificationName const PeachURLReceivedNotification;
void PeachOpenExternalURL(NSURL* url, void (^completion)(BOOL));
NSString* PeachAppleAppState(NSNotificationName transition);
