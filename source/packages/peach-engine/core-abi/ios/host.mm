#import "PeachReactViewController.h"
#import "PeachPlatform.h"
#import "../apple/PeachNativeRoutes.h"
#import <mach-o/getsect.h>
#import <mach-o/ldsyms.h>
#import <sys/mman.h>
#import <unistd.h>

static void prefetchSection(const char* name, size_t maxBytes) {
  unsigned long size = 0;
  const uint8_t* bytes = getsectiondata(&_mh_execute_header, "__TEXT", name, &size);
  if (!bytes || !size) return;
  const size_t limit = maxBytes && size > maxBytes ? maxBytes : size;
  const size_t page = size_t(sysconf(_SC_PAGESIZE));
  const uintptr_t base = uintptr_t(bytes) & ~(page - 1);
  const size_t len = (uintptr_t(bytes + limit) - base + page - 1) & ~(page - 1);
  madvise(reinterpret_cast<void*>(base), len, MADV_WILLNEED);
}

static void prefetchEmbeddedProgram(void) {
  // let the kernel read ahead the startup-ordered text prefix, LLInt bytecode handlers, builtins, and program
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    prefetchSection("__text", 6 * 1024 * 1024);
    prefetchSection("__jsc_int", 0);
    prefetchSection("__jsc_bytecode", 0);
    prefetchSection("__bun_builtins", 0);
    prefetchSection("__bun", 0);
  });
}

static PeachReactViewController* pendingController;
#if PEACH_ONE_HEADLESS
extern "C" void PeachRegisterOneHeadlessServices(dispatch_block_t start);
static __weak PeachReactViewController* activeController;
#endif

@protocol PeachNativeRouteSlots <NSObject>
+ (void)installSurfaceFactory:(UIView* (^)(NSString* name))factory;
@end

@interface PeachReactHost : UIResponder <UIWindowSceneDelegate>
@property(nonatomic, strong) UIWindow* window;
@property(nonatomic, strong) PeachReactViewController* controller;
@end

@implementation PeachReactHost
- (void)scene:(UIScene*)scene willConnectToSession:(UISceneSession*)session options:(UISceneConnectionOptions*)options {
  PeachSetLaunchURL(options.URLContexts.allObjects.firstObject.URL ?: options.userActivities.allObjects.firstObject.webpageURL);
  self.window = [[PeachInputWindow alloc] initWithWindowScene:static_cast<UIWindowScene*>(scene)];
  PeachReactViewController* controller = pendingController ?: [PeachReactViewController new];
  pendingController = nil;
  self.controller = controller;
#if PEACH_ONE_HEADLESS
  activeController = controller;
#endif
  Class<PeachNativeRouteRoot> bridgeClass = NSClassFromString(@"OneNativeRouteBridge");
  id<PeachNativeRouteRoot> routes = [bridgeClass shared];
  __weak PeachReactViewController* weak = controller;
  UIView* (^surfaceFactory)(NSString*) = ^UIView*(NSString* name) { return [weak viewForPortal:name]; };
  if (routes) {
    if ([routes respondsToSelector:@selector(installSurfaceFactory:)]) {
      [routes installSurfaceFactory:surfaceFactory];
      [routes observe:^(NSString* requests) { [weak setRouteRequests:requests]; }];
      controller.onNavigate = ^NSString*(NSString* operation, NSString* path) {
        NSError* error;
        return [routes navigate:operation path:path error:&error] ? nil : error.localizedDescription;
      };
    }
    self.window.rootViewController = [routes makeRootViewController];
  } else {
    Class<PeachNativeRouteSlots> slots = NSClassFromString(@"OneNativeRouteSlots");
    [slots installSurfaceFactory:surfaceFactory];
    self.window.rootViewController = controller;
  }
  [self.window makeKeyAndVisible];
  if (!routes) [controller startIfWindowReady];
}
- (void)scene:(UIScene*)scene openURLContexts:(NSSet<UIOpenURLContext*>*)contexts {
  for (UIOpenURLContext* context in contexts) PeachOpenURL(context.URL);
}
- (void)windowScene:(UIWindowScene*)scene didUpdateCoordinateSpace:(id<UICoordinateSpace>)previousCoordinates
  interfaceOrientation:(UIInterfaceOrientation)previousOrientation traitCollection:(UITraitCollection*)previousTraits {
  [self.controller windowGeometryChanged:self.window];
}
- (void)windowScene:(UIWindowScene*)scene didUpdateEffectiveGeometry:(UIWindowSceneGeometry*)previousGeometry {
  [self.controller windowGeometryChanged:self.window];
}
- (void)scene:(UIScene*)scene continueUserActivity:(NSUserActivity*)activity {
  if ([activity.activityType isEqualToString:NSUserActivityTypeBrowsingWeb] && activity.webpageURL) PeachOpenURL(activity.webpageURL);
}
- (void)sceneDidDisconnect:(UIScene*)scene { self.window = nil; }
@end

@interface PeachReactApp : UIResponder <UIApplicationDelegate>
// rctkeywindow reads this property when no scene owns a key window.
@property(nonatomic, strong) UIWindow* window;
@end
@implementation PeachReactApp
- (void)buildMenuWithBuilder:(id<UIMenuBuilder>)builder {
  [super buildMenuWithBuilder:builder];
  PeachBuildCommandMenu(builder);
}
- (BOOL)application:(UIApplication*)application didFinishLaunchingWithOptions:(NSDictionary*)options {
#if PEACH_ONE_HEADLESS
  PeachRegisterOneHeadlessServices(^{
    dispatch_async(dispatch_get_main_queue(), ^{
      if (activeController || pendingController) return;
      pendingController = [PeachReactViewController new];
      [pendingController startHeadless];
    });
  });
#else
  if (!pendingController && !NSClassFromString(@"OneNativeRouteBridge")) {
    pendingController = [PeachReactViewController new];
    PeachReactViewController* controller = pendingController;
    dispatch_async(dispatch_get_main_queue(), ^{ [controller prewarmForLaunch]; });
  }
#endif
  return YES;
}
- (UISceneConfiguration*)application:(UIApplication*)application configurationForConnectingSceneSession:(UISceneSession*)session
                             options:(UISceneConnectionOptions*)options {
  UISceneConfiguration* configuration = [UISceneConfiguration configurationWithName:nil sessionRole:session.role];
  configuration.delegateClass = [PeachReactHost class];
  return configuration;
}
@end

#if __has_feature(address_sanitizer)
// prebuilt libraries share container templates with the host without annotating them.
extern "C" __attribute__((used, visibility("default"))) const char* __asan_default_options() {
  return "detect_container_overflow=0:detect_leaks=0";
}
#endif

// an ios app never ends itself, and the system keeps no record of an exit(). when the engine
// refuses to start (its compiled code can't be used, no address space for its heap) it calls
// exit(), which looks like a crash to the user and leaves no report, so abort into one that names the caller.
static void reportExit(void) { abort(); }

int main(int argc, char** argv) {
  atexit(reportExit);
  prefetchEmbeddedProgram();
  @autoreleasepool { return UIApplicationMain(argc, argv, nil, NSStringFromClass(PeachReactApp.class)); }
}
