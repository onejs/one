#import <Foundation/Foundation.h>

@interface PeachDevSocket : NSObject <NSURLSessionWebSocketDelegate>
- (instancetype)initWithURL:(NSURL*)url protocols:(NSArray<NSString*>*)protocols
                      event:(void (^)(NSDictionary* event))event;
- (void)send:(NSURLSessionWebSocketMessage*)message;
- (void)close:(NSInteger)code reason:(NSString*)reason;
@end
