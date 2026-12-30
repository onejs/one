#import <Foundation/Foundation.h>

@interface OneV3Updates : NSObject
+ (NSString*)sourceForLaunch;
+ (NSString*)sourceForLaunchHeadless:(BOOL)headless;
+ (void)markLaunchSuccessful;
+ (void)resetForReload;
+ (BOOL)hasModuleSource;
+ (NSString*)sourceForModules;
+ (void)moduleUpdateFailed;
+ (BOOL)trialFailed;
@end
