#import "OneMacosTextInputHosting.h"
#include <cassert>

static void checkUndo(BOOL multiline)
{
  NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 400, 200)
      styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
  auto makeInput = [&]() {
    auto *host = [[OneMacosTextInputHostView alloc] initWithFrame:NSMakeRect(0, 0, 320, 80)];
    [window.contentView addSubview:host];
    [host configure:@{ @"multiline": @(multiline), @"text": @"" }
          attributes:@{ NSFontAttributeName: [NSFont systemFontOfSize:14] }];
    [host command:@"focus" args:@[]];
    return host;
  };
  auto type = [&](NSString *text) {
    auto *editor = (NSTextView *)window.firstResponder;
    assert([editor isKindOfClass:NSTextView.class]);
    [editor insertText:text replacementRange:NSMakeRange(NSNotFound, 0)];
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
  };

  auto *first = makeInput();
  type(@"draft");
  [first applyText:@"draft" eventCount:first.eventCount];
  [window.firstResponder tryToPerform:@selector(undo:) with:nil];
  assert(first.text.length == 0);
  [window.firstResponder tryToPerform:@selector(redo:) with:nil];
  assert([first.text isEqualToString:@"draft"]);

  auto *second = makeInput();
  type(@"message");
  [second applyText:@"" eventCount:second.eventCount];
  [window.firstResponder tryToPerform:@selector(undo:) with:nil];
  assert(second.text.length == 0);
  assert(!window.firstResponder.undoManager.canRedo);
  type(@"next");
  [window.firstResponder tryToPerform:@selector(undo:) with:nil];
  assert(second.text.length == 0);

  [first command:@"focus" args:@[]];
  [window.firstResponder tryToPerform:@selector(undo:) with:nil];
  assert(first.text.length == 0);
}

int main()
{
  @autoreleasepool {
    [NSApplication sharedApplication];
    checkUndo(YES);
    checkUndo(NO);
  }
}
