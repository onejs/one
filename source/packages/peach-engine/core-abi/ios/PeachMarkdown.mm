#import "PeachMarkdown.h"
#include <TargetConditionals.h>
#if TARGET_OS_IOS
#import "PeachDiagnostics.h"
#import "PeachText.h"
#endif
#include "../core/core.h"
#include "../../native/core/markdown/markdown_values.h"
#include "../text/text_record.h"
#include <memory>

namespace markdown = peach::markdown;

namespace {
class FoundationMarkdownBridge {
 public:
  NSMutableDictionary* object() { return [NSMutableDictionary dictionary]; }
  NSMutableArray* array(size_t capacity) {
    return [NSMutableArray arrayWithCapacity:capacity];
  }
  NSString* text(std::string_view bytes) {
    return [[NSString alloc] initWithBytes:bytes.empty() ? "" : bytes.data()
                                   length:bytes.size() encoding:NSUTF8StringEncoding];
  }
  NSNumber* number(double value) { return @(value); }
  NSNumber* boolean(bool value) { return @(value); }
  void put(NSMutableDictionary* record, const char* key, id value) {
    record[@(key)] = value;
  }
  void put(NSMutableArray* array, size_t, id value) {
    [array addObject:value];
  }
};
}

@implementation PeachMarkdown {
  peach_core* _core;
  std::unique_ptr<markdown::HostMarkdown> _host;
}
+ (void)prefetch:(std::string_view)bytes streaming:(BOOL)streaming {
  markdown::HostMarkdown::prefetch(bytes, streaming);
}
- (instancetype)initWithCore:(peach_core*)core {
  if ((self = [super init])) {
    _core = core;
    _host = std::make_unique<markdown::HostMarkdown>(core);
  }
  return self;
}
- (peach_status)releaseNode:(peach_node)parent {
  return _host->release(parent);
}
- (peach_node)naturalHeightRoot:(peach_node)parent {
  return _host->naturalHeightRoot(parent);
}
#if TARGET_OS_IOS
- (void)prepareColdText:(peach_node)parent shaper:(PeachText*)shaper {
  if (!shaper || !_host->naturalHeightRoot(parent)) return;
  const auto* document = _host->document(parent);
  peach_markdown_stats stats{};
  if (peach_markdown_get_stats(document, &stats) || stats.blocks < 64) return;
  peach_rect frame{};
  if (peach_node_frame(_core, parent, &frame) || frame.width <= 0) return;
  std::vector<peach_node> paragraphs;
  for (uint32_t index = 0; index < stats.blocks; ++index) {
    const auto block = markdown::presentation(*document, index);
    if (block.depth == 0 && block.kind == PEACH_MARKDOWN_PARAGRAPH && !block.content) paragraphs.push_back(block.node);
  }
  if (paragraphs.size() < 64) return;
  // preparing a record can grow the store, so borrow pointers only after all are ready.
  for (const auto node : paragraphs) {
    const int slot = peach_core_impl::slotOf(_core, node);
    if (slot >= 0 && peach_core_impl::live(_core, slot)) peach_core_impl::textPrepare(_core, slot);
  }
  std::vector<const peach_text_record*> records;
  records.reserve(paragraphs.size());
  for (const auto node : paragraphs) {
    const peach_text_record* record = nullptr;
    if (peach_text_record_read(_core, node, &record) == PEACH_OK) records.push_back(record);
  }
  [shaper prepareMeasurements:records width:static_cast<float>(frame.width)];
}
#endif
- (peach_status)toggleTask:(peach_node)parent block:(uint32_t)block result:(NSDictionary**)result {
  peach_markdown_task task;
  if (auto status = _host->toggleTask(parent, block, task)) return status;
  NSString* text = [[NSString alloc] initWithBytes:task.text length:task.text_len encoding:NSUTF8StringEncoding];
  text = [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
  *result = @{@"index":@(task.index), @"checked":@(task.checked != 0), @"text":text};
  return PEACH_OK;
}
- (peach_status)update:(peach_node)parent surface:(peach_surface)surface
                bytes:(std::string_view)bytes configuration:(std::string_view)configuration
                 edit:(PeachMarkdownEdit)edit streaming:(BOOL)streaming full:(BOOL)full
           taskToggle:(BOOL)taskToggle firstRow:(int64_t)firstRow endRow:(uint32_t)endRow
         sealedSource:(size_t*)sealedSource result:(NSDictionary**)result {
#if TARGET_OS_IOS
  const PeachStallPhaseScope stallScope(PeachStallPhase::Markdown);
#endif
  markdown::HostUpdate response;
  const auto status = _host->update(parent, surface, bytes, configuration,
      static_cast<markdown::Edit>(edit), streaming, full, taskToggle, firstRow, endRow, response);
  if (status) return status;
  *sealedSource = response.sealedSource;
  if (response.changed) {
    FoundationMarkdownBridge bridge;
    *result = markdown::updateValue(bridge, response);
  }
  return PEACH_OK;
}
@end
