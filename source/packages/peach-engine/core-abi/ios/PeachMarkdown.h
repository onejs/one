#pragma once
#import <Foundation/Foundation.h>
#include <TargetConditionals.h>
#include "../peach_core_markdown.h"
#include <string_view>
@class PeachText;

enum class PeachMarkdownEdit { append, replaceOpen, reset };

@interface PeachMarkdown : NSObject
+ (void)prefetch:(std::string_view)bytes streaming:(BOOL)streaming;
- (instancetype)initWithCore:(peach_core*)core;
- (peach_status)update:(peach_node)parent surface:(peach_surface)surface
                bytes:(std::string_view)bytes configuration:(std::string_view)configuration
                 edit:(PeachMarkdownEdit)edit streaming:(BOOL)streaming full:(BOOL)full
           taskToggle:(BOOL)taskToggle firstRow:(int64_t)firstRow endRow:(uint32_t)endRow
         sealedSource:(size_t*)sealedSource result:(NSDictionary**)result;
- (peach_status)releaseNode:(peach_node)parent;
- (peach_node)naturalHeightRoot:(peach_node)parent;
- (peach_status)toggleTask:(peach_node)parent block:(uint32_t)block result:(NSDictionary**)result;
#if TARGET_OS_IOS
- (void)prepareColdText:(peach_node)parent shaper:(PeachText*)shaper;
#endif
@end
