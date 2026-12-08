#import <Foundation/Foundation.h>

@class PeachMount;

@interface PeachRenderHighlights : NSObject
- (BOOL)enqueue:(NSArray*)batch;
- (void)presentInMount:(PeachMount*)mount;
@end
