#import "PeachContainer.h"

@interface PeachDOMHost : NSObject <PeachContainer>
@end

// an html <iframe>, framed by a web view (packages/one-runtime/src/core/native/iframe-container.ts)
@interface PeachIFrame : NSObject <PeachContainer>
@end
