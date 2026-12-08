#import <Foundation/Foundation.h>

@interface OneV3Updates : NSObject
+ (NSString*)sourceForLaunch;
+ (void)markLaunchSuccessful;
+ (void)resetForReload;
+ (BOOL)hasModuleSource;
+ (NSString*)sourceForModules;
+ (void)moduleUpdateFailed;
@end
