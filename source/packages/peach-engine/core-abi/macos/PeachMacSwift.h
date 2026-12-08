#pragma once
#import <AppKit/AppKit.h>

#ifdef __cplusplus
extern "C" {
#endif
void PeachMacLoadSwiftPackages(void);
void PeachMacLoadSwiftPackage(NSString* package);
#ifdef __cplusplus
}
#endif

@interface PeachMacSwiftHostView : NSView
@property(nonatomic, copy) void (^onEvent)(NSString*, NSString*);
- (void)configureWithPackage:(NSString*)package view:(NSString*)view contractHash:(NSString*)hash
    props:(NSString*)props fill:(BOOL)fill;
@end

@interface PeachMacSwiftCommands : NSObject
+ (void)callWithModule:(NSString*)module method:(NSString*)method args:(NSString*)args
    hash:(NSString*)hash completion:(void (^)(NSString*, NSString*))completion;
@end
