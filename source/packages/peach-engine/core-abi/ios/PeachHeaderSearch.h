#pragma once

#import "PeachContainer.h"
#include "../../native/core/containers/stack_record.h"

@interface PeachHeaderSearch : NSObject <UISearchBarDelegate, UISearchControllerDelegate>
@property(nonatomic, copy) void (^emit)(NSString* event, NSString* text);
- (void)configure:(const peach_container::StackSearchBar&)spec inItem:(UINavigationItem*)item;
- (void)perform:(const peach_container::StackSearchCommand&)command;
@end
