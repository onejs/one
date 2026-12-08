#import "PeachPlatform.h"
#import "PeachProfiler.h"
#import "PeachText.h"
#import <UIKit/UIKit.h>
#import <CoreText/CoreText.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string_view>
#include <unordered_map>
#include <utility>
#include "../peach_core_css.h"
#include "../core/css.h"
#if !PEACH_PLAIN_IOS
#import "../native/PeachSettings.h"
#import <React/RCTBridgeModule.h>
#import <React/RCTEventEmitter.h>
#endif

namespace {
NSURL* launchURL;
#if !PEACH_PLAIN_IOS
UIWindow* appWindow() {
  for (UIScene* scene in UIApplication.sharedApplication.connectedScenes)
    if ([scene isKindOfClass:UIWindowScene.class])
      for (UIWindow* window in static_cast<UIWindowScene*>(scene).windows)
        if (window.isKeyWindow) return window;
  return nil;
}
#endif
}

void PeachSetWindowAppearance(UIWindow* window, NSString* style) {
  window.overrideUserInterfaceStyle = [style isEqualToString:@"dark"] ? UIUserInterfaceStyleDark
    : [style isEqualToString:@"light"] ? UIUserInterfaceStyleLight : UIUserInterfaceStyleUnspecified;
}

uint32_t PeachColorTraits(UITraitCollection* traits) {
  return (traits.accessibilityContrast == UIAccessibilityContrastHigh ? PEACH_CSS_COLOR_HIGH_CONTRAST : 0) |
    (traits.userInterfaceLevel == UIUserInterfaceLevelElevated ? PEACH_CSS_COLOR_ELEVATED : 0);
}

namespace {
struct PlatformColorSpec {
  std::string_view suffix;
  UIColor* (*color)(void);
};

constexpr PlatformColorSpec kPlatformColors[] = {
#define PEACH_IOS_COLOR_KEYWORD(suffix, role) {suffix, [] { return UIColor.role##Color; }},
#include "../../native/core/css/ios_color_keywords.inc"
#undef PEACH_IOS_COLOR_KEYWORD
};
constexpr std::string_view kPlatformColorPrefix = "-apple-system-";
constexpr size_t kPlatformColorModes = 8;

bool asciiEqualsIgnoreCase(const char* data, size_t length, std::string_view literal) {
  if (length != literal.size()) return false;
  for (size_t index = 0; index < length; ++index) {
    unsigned char ch = static_cast<unsigned char>(data[index]);
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<unsigned char>(ch + ('a' - 'A'));
    if (ch != static_cast<unsigned char>(literal[index])) return false;
  }
  return true;
}

int findPlatformColorIndex(const char* keyword, size_t length) {
  constexpr size_t prefixLength = kPlatformColorPrefix.size();
  if (length <= prefixLength || !asciiEqualsIgnoreCase(keyword, prefixLength, kPlatformColorPrefix))
    return -1;
  for (size_t index = 0; index < std::size(kPlatformColors); ++index) {
    if (asciiEqualsIgnoreCase(keyword + prefixLength, length - prefixLength, kPlatformColors[index].suffix))
      return static_cast<int>(index);
  }
  return -1;
}

struct CachedPlatformColor {
  std::atomic<uint8_t> state{0}; // 0 = empty, 1 = valid, 2 = invalid
  double rgba[4]{0, 0, 0, 0};
};
} // namespace

UIColor* PeachPlatformColor(NSString* keyword) {
  if (!keyword) return nil;
  const char* utf8 = keyword.UTF8String;
  if (!utf8) return nil;
  const int index = findPlatformColorIndex(utf8, std::strlen(utf8));
  return index >= 0 ? kPlatformColors[index].color() : nil;
}

uint32_t PeachResolvePlatformColor(const char* keyword, size_t length, uint32_t dark,
    uint32_t traits, double rgba[4]) {
  if (!keyword || !length) return 0;
  const int colorIndex = findPlatformColorIndex(keyword, length);
  if (colorIndex < 0) return 0;
  const size_t modeIndex =
    (dark ? 1u : 0u) |
    ((traits & PEACH_CSS_COLOR_HIGH_CONTRAST) ? 2u : 0u) |
    ((traits & PEACH_CSS_COLOR_ELEVATED) ? 4u : 0u);
  static CachedPlatformColor cache[std::size(kPlatformColors)][kPlatformColorModes];
  CachedPlatformColor& entry = cache[colorIndex][modeIndex];
  uint8_t state = entry.state.load(std::memory_order_acquire);
  if (state == 0) {
    static std::mutex mutex;
    std::lock_guard<std::mutex> lock(mutex);
    state = entry.state.load(std::memory_order_relaxed);
    if (state == 0) {
      UIColor* color = kPlatformColors[colorIndex].color();
      UITraitCollection* appearance = [UITraitCollection traitCollectionWithTraitsFromCollections:@[
        [UITraitCollection traitCollectionWithUserInterfaceStyle:dark ? UIUserInterfaceStyleDark : UIUserInterfaceStyleLight],
        [UITraitCollection traitCollectionWithAccessibilityContrast:traits & PEACH_CSS_COLOR_HIGH_CONTRAST
          ? UIAccessibilityContrastHigh : UIAccessibilityContrastNormal],
        [UITraitCollection traitCollectionWithUserInterfaceLevel:traits & PEACH_CSS_COLOR_ELEVATED
          ? UIUserInterfaceLevelElevated : UIUserInterfaceLevelBase],
      ]];
      double resolved[4]{0, 0, 0, 0};
      const BOOL ok = [[color resolvedColorWithTraitCollection:appearance]
        getRed:resolved green:resolved + 1 blue:resolved + 2 alpha:resolved + 3];
      if (ok) std::memcpy(entry.rgba, resolved, sizeof(resolved));
      state = ok ? 1 : 2;
      entry.state.store(state, std::memory_order_release);
    }
  }
  if (state != 1) return 0;
  std::memcpy(rgba, entry.rgba, sizeof(entry.rgba));
  return 1;
}

namespace {
constexpr uint32_t kLargeTextSize = 3;

NSArray<UIContentSizeCategory>* contentSizeCategories() {
  static NSArray<UIContentSizeCategory>* const categories = @[UIContentSizeCategoryExtraSmall,
    UIContentSizeCategorySmall, UIContentSizeCategoryMedium, UIContentSizeCategoryLarge,
    UIContentSizeCategoryExtraLarge, UIContentSizeCategoryExtraExtraLarge, UIContentSizeCategoryExtraExtraExtraLarge,
    UIContentSizeCategoryAccessibilityMedium, UIContentSizeCategoryAccessibilityLarge,
    UIContentSizeCategoryAccessibilityExtraLarge, UIContentSizeCategoryAccessibilityExtraExtraLarge,
    UIContentSizeCategoryAccessibilityExtraExtraExtraLarge];
  return categories;
}
uint32_t textSize(UIContentSizeCategory category) {
  if (!category || [category isEqualToString:UIContentSizeCategoryLarge]) return kLargeTextSize;
  const NSUInteger index = [contentSizeCategories() indexOfObject:category];
  return index == NSNotFound ? kLargeTextSize : uint32_t(index);
}

// webkit's -apple-system-* font keywords: the text style's font at the preferred content size
uint32_t resolvePlatformFont(const char* keyword, size_t length, uint32_t textSize, double sizeWeight[2]) {
  if (!keyword || length <= 14 || std::memcmp(keyword, "-apple-system-", 14) != 0) return 0;
  struct PlatformFontSpec {
    std::string_view suffix;
    UIFontTextStyle style;
  };
  static const PlatformFontSpec specs[9] = {
    {"headline", UIFontTextStyleHeadline},
    {"body", UIFontTextStyleBody},
    {"subheadline", UIFontTextStyleSubheadline},
    {"footnote", UIFontTextStyleFootnote},
    {"caption1", UIFontTextStyleCaption1},
    {"caption2", UIFontTextStyleCaption2},
    {"title1", UIFontTextStyleTitle1},
    {"title2", UIFontTextStyleTitle2},
    {"title3", UIFontTextStyleTitle3},
  };
  int styleIndex = -1;
  const std::string_view tail(keyword + 14, length - 14);
  for (size_t index = 0; index < 9; ++index) {
    if (tail == specs[index].suffix) {
      styleIndex = static_cast<int>(index);
      break;
    }
  }
  NSArray<UIContentSizeCategory>* categories = contentSizeCategories();
  if (styleIndex < 0 || textSize >= categories.count || textSize >= 12) return 0;
  const size_t boldIndex = UIAccessibilityIsBoldTextEnabled() ? 1 : 0;
  struct CachedPlatformFont {
    std::atomic<bool> ready{false};
    double size = 0;
    double weight = 400;
  };
  static CachedPlatformFont cache[9][12][2];
  CachedPlatformFont& entry = cache[styleIndex][textSize][boldIndex];
  if (!entry.ready.load(std::memory_order_acquire)) {
    static std::mutex mutex;
    std::lock_guard<std::mutex> lock(mutex);
    if (!entry.ready.load(std::memory_order_relaxed)) {
      UIFont* font = [UIFont preferredFontForTextStyle:specs[styleIndex].style compatibleWithTraitCollection:
        [UITraitCollection traitCollectionWithPreferredContentSizeCategory:categories[textSize]]];
      // a text style descriptor names its style, not its weight; the resolved font carries the weight
      NSDictionary* traits = CFBridgingRelease(CTFontCopyTraits((__bridge CTFontRef)font));
      const double weight = [traits[(__bridge NSString*)kCTFontWeightTrait] doubleValue];
      // the css weight whose UIFontWeight constant is nearest
      const std::pair<double, double> weights[] = {{UIFontWeightUltraLight, 100}, {UIFontWeightThin, 200},
        {UIFontWeightLight, 300}, {UIFontWeightRegular, 400}, {UIFontWeightMedium, 500}, {UIFontWeightSemibold, 600},
        {UIFontWeightBold, 700}, {UIFontWeightHeavy, 800}, {UIFontWeightBlack, 900}};
      double css = 400, distance = INFINITY;
      for (const auto& [ui, value] : weights)
        if (std::abs(ui - weight) < distance) {
          distance = std::abs(ui - weight);
          css = value;
        }
      entry.size = font.pointSize;
      entry.weight = css;
      entry.ready.store(true, std::memory_order_release);
    }
  }
  sizeWeight[0] = entry.size;
  sizeWeight[1] = entry.weight;
  return 1;
}

double scaleCssFont(double size, uint32_t category) {
  static UIFontTextStyle const styles[] = {UIFontTextStyleCaption2, UIFontTextStyleCaption1,
    UIFontTextStyleFootnote, UIFontTextStyleSubheadline, UIFontTextStyleCallout, UIFontTextStyleBody,
    UIFontTextStyleTitle3, UIFontTextStyleTitle2, UIFontTextStyleTitle1, UIFontTextStyleLargeTitle};
  static const auto nominalSizes = [] {
    const auto traits = [UITraitCollection traitCollectionWithPreferredContentSizeCategory:UIContentSizeCategoryLarge];
    std::array<double, std::size(styles)> sizes;
    std::transform(std::begin(styles), std::end(styles), sizes.begin(), [&](UIFontTextStyle style) {
      return [UIFont preferredFontForTextStyle:style compatibleWithTraitCollection:traits].pointSize;
    });
    return sizes;
  }();
  static NSArray<UITraitCollection*>* const traits = [] {
    NSMutableArray<UITraitCollection*>* values = [NSMutableArray new];
    for (UIContentSizeCategory sizeCategory in contentSizeCategories())
      [values addObject:[UITraitCollection traitCollectionWithPreferredContentSizeCategory:sizeCategory]];
    return [values copy];
  }();
  static thread_local std::array<std::unordered_map<double, double>, 12> scales;
  auto& cache = scales[category];
  if (const auto found = cache.find(size); found != cache.end()) return found->second;
  const auto nearest = std::min_element(nominalSizes.begin(), nominalSizes.end(), [size](double a, double b) {
    return std::abs(a - size) < std::abs(b - size);
  });
  const auto metrics = [UIFontMetrics metricsForTextStyle:styles[nearest - nominalSizes.begin()]];
  const double scaled = [metrics scaledValueForValue:size compatibleWithTraitCollection:traits[category]];
  if (cache.size() < 128) cache.emplace(size, scaled);
  return scaled;
}
}

double PeachBodyTextScale(UIContentSizeCategory category) {
  const uint32_t size = textSize(category);
  if (size == kLargeTextSize) return 1;
  static std::array<std::atomic<double>, 12> scales{};
  auto& entry = scales[size];
  if (const double cached = entry.load(std::memory_order_relaxed)) return cached;
  const auto bodySize = [](UIContentSizeCategory value) {
    return [UIFont preferredFontForTextStyle:UIFontTextStyleBody compatibleWithTraitCollection:
      [UITraitCollection traitCollectionWithPreferredContentSizeCategory:value]].pointSize;
  };
  static const double large = bodySize(UIContentSizeCategoryLarge);
  const double scale = bodySize(contentSizeCategories()[size]) / large;
  entry.store(scale, std::memory_order_relaxed);
  return scale;
}

void PeachUpdatePlatformText(peach_core* core, UITraitCollection* traits) {
  if (!core) return;
  UIContentSizeCategory category = traits.preferredContentSizeCategory;
  PeachTextSetBodyScale(core, PeachBodyTextScale(category));
#ifndef PEACH_NO_CSS_CASCADE
  peach_core_impl::cssPlatformFonts(core, resolvePlatformFont, textSize(category), scaleCssFont);
#endif
}

void PeachSetLaunchURL(NSURL* url) {
  if (PeachProfilerHandleURL(url)) return;
  launchURL = url;
}
NSURL* PeachLaunchURL(void) { return launchURL; }
NSNotificationName const PeachURLReceivedNotification = @"PeachOpenURL";
void PeachOpenURL(NSURL* url) {
  if (PeachProfilerHandleURL(url)) return;
  [NSNotificationCenter.defaultCenter postNotificationName:PeachURLReceivedNotification object:url];
}
void PeachOpenExternalURL(NSURL* url, void (^completion)(BOOL)) {
  [UIApplication.sharedApplication openURL:url options:@{} completionHandler:completion];
}

NSString* PeachAppleAppState(NSNotificationName transition) {
  if ([transition isEqualToString:UIApplicationWillResignActiveNotification]) return @"inactive";
  if ([transition isEqualToString:UIApplicationWillEnterForegroundNotification]) return @"background";
  switch (UIApplication.sharedApplication.applicationState) {
    case UIApplicationStateActive: return @"active";
    case UIApplicationStateBackground: return @"background";
    case UIApplicationStateInactive: return @"inactive";
  }
}

#if !PEACH_PLAIN_IOS
@interface PeachAppState : RCTEventEmitter <RCTBridgeModule>
@end
@implementation PeachAppState {
  NSString* _last;
}
RCT_EXPORT_MODULE(AppState)
+ (BOOL)requiresMainQueueSetup { return YES; }
- (dispatch_queue_t)methodQueue { return dispatch_get_main_queue(); }
- (NSDictionary*)constantsToExport { return @{@"initialAppState": PeachAppleAppState(nil)}; }
- (NSArray<NSString*>*)supportedEvents { return @[@"appStateDidChange", @"memoryWarning"]; }
- (void)startObserving {
  for (NSString* name in @[UIApplicationDidBecomeActiveNotification, UIApplicationDidEnterBackgroundNotification,
      UIApplicationDidFinishLaunchingNotification, UIApplicationWillResignActiveNotification, UIApplicationWillEnterForegroundNotification])
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(stateChanged:) name:name object:nil];
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(memoryWarning)
    name:UIApplicationDidReceiveMemoryWarningNotification object:nil];
}
- (void)stopObserving { [NSNotificationCenter.defaultCenter removeObserver:self]; }
- (void)stateChanged:(NSNotification*)note {
  NSString* state = PeachAppleAppState(note.name);
  if ([_last isEqualToString:state]) return;
  _last = state;
  [self sendEventWithName:@"appStateDidChange" body:@{@"app_state": state}];
}
- (void)memoryWarning { [self sendEventWithName:@"memoryWarning" body:nil]; }
RCT_EXPORT_METHOD(getCurrentAppState:(RCTResponseSenderBlock)callback error:(RCTResponseSenderBlock)error) {
  callback(@[@{@"app_state": PeachAppleAppState(nil)}]);
}
@end

namespace {
struct AccessibilitySetting {
  NSNotificationName notification;
  NSString* event;
  BOOL (*read)();
};
const AccessibilitySetting accessibilitySettings[] = {
  {UIAccessibilityBoldTextStatusDidChangeNotification, @"boldTextChanged", UIAccessibilityIsBoldTextEnabled},
  {UIAccessibilityGrayscaleStatusDidChangeNotification, @"grayscaleChanged", UIAccessibilityIsGrayscaleEnabled},
  {UIAccessibilityInvertColorsStatusDidChangeNotification, @"invertColorsChanged", UIAccessibilityIsInvertColorsEnabled},
  {UIAccessibilityReduceMotionStatusDidChangeNotification, @"reduceMotionChanged", UIAccessibilityIsReduceMotionEnabled},
  {UIAccessibilityDarkerSystemColorsStatusDidChangeNotification, @"darkerSystemColorsChanged", UIAccessibilityDarkerSystemColorsEnabled},
  {UIAccessibilityReduceTransparencyStatusDidChangeNotification, @"reduceTransparencyChanged", UIAccessibilityIsReduceTransparencyEnabled},
  {UIAccessibilityVoiceOverStatusDidChangeNotification, @"screenReaderChanged", UIAccessibilityIsVoiceOverRunning},
};
}

@interface PeachAccessibilityManager : RCTEventEmitter <RCTBridgeModule>
@end
@implementation PeachAccessibilityManager {
  NSMutableDictionary<NSString*, NSNumber*>* _settings;
}
RCT_EXPORT_MODULE(AccessibilityManager)
+ (BOOL)requiresMainQueueSetup { return YES; }
- (dispatch_queue_t)methodQueue { return dispatch_get_main_queue(); }
- (instancetype)init {
  // accessibilityinfo subscribes to the device emitter directly.
  if ((self = [super initWithDisabledObservation])) {
    _settings = [NSMutableDictionary dictionary];
    for (const auto& setting : accessibilitySettings) {
      _settings[setting.event] = @(setting.read());
      [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(settingChanged:)
        name:setting.notification object:nil];
    }
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(announcementFinished:)
      name:UIAccessibilityAnnouncementDidFinishNotification object:nil];
  }
  return self;
}
- (NSArray<NSString*>*)supportedEvents {
  return [_settings.allKeys arrayByAddingObject:@"announcementFinished"];
}
- (void)invalidate { [NSNotificationCenter.defaultCenter removeObserver:self]; }
- (void)settingChanged:(NSNotification*)notification {
  for (const auto& setting : accessibilitySettings) {
    if (![notification.name isEqualToString:setting.notification]) continue;
    NSNumber* value = @(setting.read());
    if ([_settings[setting.event] isEqualToNumber:value]) return;
    _settings[setting.event] = value;
    if (self.callableJSModules) [self sendEventWithName:setting.event body:value];
    return;
  }
}
- (void)announcementFinished:(NSNotification*)notification {
  id announcement = notification.userInfo[UIAccessibilityAnnouncementKeyStringValue];
  id success = notification.userInfo[UIAccessibilityAnnouncementKeyWasSuccessful];
  if (self.callableJSModules && announcement && success)
    [self sendEventWithName:@"announcementFinished" body:@{@"announcement": announcement, @"success": success}];
}
#define ACCESSIBILITY_STATE(method, read) \
  RCT_EXPORT_METHOD(method:(RCTResponseSenderBlock)success onError:(RCTResponseSenderBlock)error) { \
    success(@[@(read())]); \
  }
ACCESSIBILITY_STATE(getCurrentBoldTextState, UIAccessibilityIsBoldTextEnabled)
ACCESSIBILITY_STATE(getCurrentGrayscaleState, UIAccessibilityIsGrayscaleEnabled)
ACCESSIBILITY_STATE(getCurrentInvertColorsState, UIAccessibilityIsInvertColorsEnabled)
ACCESSIBILITY_STATE(getCurrentReduceMotionState, UIAccessibilityIsReduceMotionEnabled)
ACCESSIBILITY_STATE(getCurrentDarkerSystemColorsState, UIAccessibilityDarkerSystemColorsEnabled)
ACCESSIBILITY_STATE(getCurrentPrefersCrossFadeTransitionsState, UIAccessibilityPrefersCrossFadeTransitions)
ACCESSIBILITY_STATE(getCurrentReduceTransparencyState, UIAccessibilityIsReduceTransparencyEnabled)
ACCESSIBILITY_STATE(getCurrentVoiceOverState, UIAccessibilityIsVoiceOverRunning)
#undef ACCESSIBILITY_STATE

RCT_EXPORT_METHOD(announceForAccessibility:(NSString*)announcement) {
  UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, announcement);
}
RCT_EXPORT_METHOD(announceForAccessibilityWithOptions:(NSString*)announcement options:(NSDictionary*)options) {
  NSMutableDictionary* attributes = [NSMutableDictionary dictionary];
  NSNumber* queue = options[@"queue"];
  if (queue) attributes[UIAccessibilitySpeechAttributeQueueAnnouncement] = queue;
  NSDictionary* priorities = @{@"low": UIAccessibilityPriorityLow, @"default": UIAccessibilityPriorityDefault,
    @"high": UIAccessibilityPriorityHigh};
  NSString* priority = options[@"priority"];
  if (priority) attributes[UIAccessibilitySpeechAttributeAnnouncementPriority] = priorities[priority];
  id value = attributes.count ? [[NSAttributedString alloc] initWithString:announcement attributes:attributes] : announcement;
  UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, value);
}
@end

@interface PeachAppearance : RCTEventEmitter <RCTBridgeModule>
@end
@implementation PeachAppearance {
  id<UITraitChangeRegistration> _registration;
  __weak UIWindow* _window;
}
RCT_EXPORT_MODULE(Appearance)
+ (BOOL)requiresMainQueueSetup { return YES; }
- (dispatch_queue_t)methodQueue { return dispatch_get_main_queue(); }
- (NSArray<NSString*>*)supportedEvents { return @[@"appearanceChanged"]; }
RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(getColorScheme) {
  return appWindow().traitCollection.userInterfaceStyle == UIUserInterfaceStyleDark ? @"dark" : @"light";
}
RCT_EXPORT_METHOD(setColorScheme:(NSString*)style) {
  PeachSetWindowAppearance(appWindow(), style);
}
- (void)startObserving {
  _window = appWindow();
  __weak PeachAppearance* weakSelf = self;
  _registration = [_window registerForTraitChanges:@[UITraitUserInterfaceStyle.class]
    withHandler:^(id<UITraitEnvironment> environment, UITraitCollection* previous) {
      PeachAppearance* owner = weakSelf;
      [owner sendEventWithName:@"appearanceChanged" body:@{@"colorScheme": [owner getColorScheme]}];
    }];
}
- (void)stopObserving {
  if (_registration) [_window unregisterForTraitChanges:_registration];
  _registration = nil;
}
@end

@interface PeachI18nManager : NSObject <RCTBridgeModule>
@end
@implementation PeachI18nManager
RCT_EXPORT_MODULE(I18nManager)
- (instancetype)init {
  if ((self = [super init])) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
      [NSUserDefaults.standardUserDefaults setBool:YES forKey:@"RCTI18nUtil_makeRTLFlipLeftAndRightStyles"];
    });
  }
  return self;
}
+ (BOOL)requiresMainQueueSetup { return YES; }
- (dispatch_queue_t)methodQueue { return dispatch_get_main_queue(); }
- (NSDictionary*)constantsToExport {
  NSUserDefaults* preferences = NSUserDefaults.standardUserDefaults;
  const BOOL allowed = ![preferences objectForKey:@"RCTI18nUtil_allowRTL"] ||
    [preferences boolForKey:@"RCTI18nUtil_allowRTL"];
  const BOOL forced = [preferences boolForKey:@"RCTI18nUtil_forceRTL"];
  const BOOL rightToLeft = [NSParagraphStyle defaultWritingDirectionForLanguage:nil] == NSWritingDirectionRightToLeft;
  return @{@"isRTL": @(forced || (allowed && rightToLeft)),
    @"doLeftAndRightSwapInRTL": @([preferences boolForKey:@"RCTI18nUtil_makeRTLFlipLeftAndRightStyles"])};
}
RCT_EXPORT_METHOD(allowRTL:(BOOL)value) {
  [NSUserDefaults.standardUserDefaults setBool:value forKey:@"RCTI18nUtil_allowRTL"];
  [NSUserDefaults.standardUserDefaults synchronize];
}
RCT_EXPORT_METHOD(forceRTL:(BOOL)value) {
  [NSUserDefaults.standardUserDefaults setBool:value forKey:@"RCTI18nUtil_forceRTL"];
  [NSUserDefaults.standardUserDefaults synchronize];
}
RCT_EXPORT_METHOD(swapLeftAndRightInRTL:(BOOL)value) {
  [NSUserDefaults.standardUserDefaults setBool:value forKey:@"RCTI18nUtil_makeRTLFlipLeftAndRightStyles"];
  [NSUserDefaults.standardUserDefaults synchronize];
}
@end

// React Native's RCTSettingsManager over the standard user defaults, launch arguments included
@interface PeachSettingsManager : NSObject <RCTBridgeModule>
@end
@implementation PeachSettingsManager
RCT_EXPORT_MODULE(SettingsManager)
- (NSDictionary*)constantsToExport {
  return @{@"settings": PeachSettingsJSON(NSUserDefaults.standardUserDefaults.dictionaryRepresentation)};
}
RCT_EXPORT_METHOD(setValues:(NSDictionary*)values) {
  PeachSetSettings(NSUserDefaults.standardUserDefaults, values);
}
RCT_EXPORT_METHOD(deleteValues:(NSArray<NSString*>*)keys) {
  for (NSString* key in keys) [NSUserDefaults.standardUserDefaults removeObjectForKey:key];
}
@end

@interface PeachLinkingManager : RCTEventEmitter <RCTBridgeModule>
@end
@implementation PeachLinkingManager
RCT_EXPORT_MODULE(LinkingManager)
+ (BOOL)requiresMainQueueSetup { return YES; }
- (dispatch_queue_t)methodQueue { return dispatch_get_main_queue(); }
- (NSArray<NSString*>*)supportedEvents { return @[@"url"]; }
- (void)startObserving {
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(opened:) name:PeachURLReceivedNotification object:nil];
}
- (void)stopObserving { [NSNotificationCenter.defaultCenter removeObserver:self]; }
- (void)opened:(NSNotification*)note { [self sendEventWithName:@"url" body:@{@"url": [note.object absoluteString]}]; }
RCT_EXPORT_METHOD(getInitialURL:(RCTPromiseResolveBlock)resolve reject:(RCTPromiseRejectBlock)reject) {
  resolve(launchURL.absoluteString ?: NSNull.null);
}
RCT_EXPORT_METHOD(openURL:(NSString*)address resolve:(RCTPromiseResolveBlock)resolve reject:(RCTPromiseRejectBlock)reject) {
  NSURL* url = [NSURL URLWithString:address];
  if (!url) { reject(@"EUNSPECIFIED", @"Invalid URL", nil); return; }
  PeachOpenExternalURL(url, ^(BOOL opened) {
    if (opened) resolve(@YES);
    else reject(@"EUNSPECIFIED", [@"Unable to open URL: " stringByAppendingString:address], nil);
  });
}
RCT_EXPORT_METHOD(canOpenURL:(NSString*)address resolve:(RCTPromiseResolveBlock)resolve reject:(RCTPromiseRejectBlock)reject) {
  NSURL* url = [NSURL URLWithString:address];
  const BOOL opened = url && [UIApplication.sharedApplication canOpenURL:url];
  if (!opened && ![@[@"http", @"https"] containsObject:url.scheme.lowercaseString] &&
      ![[NSBundle.mainBundle objectForInfoDictionaryKey:@"LSApplicationQueriesSchemes"] containsObject:url.scheme]) {
    reject(@"EUNSPECIFIED", [NSString stringWithFormat:@"Unable to open URL: %@. Add %@ to LSApplicationQueriesSchemes in your Info.plist.", address, url.scheme], nil);
    return;
  }
  resolve(@(opened));
}
RCT_EXPORT_METHOD(openSettings:(RCTPromiseResolveBlock)resolve reject:(RCTPromiseRejectBlock)reject) {
  [self openURL:UIApplicationOpenSettingsURLString resolve:resolve reject:reject];
}
@end
#endif
