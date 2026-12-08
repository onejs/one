#pragma once

#include "presentation.h"
#include "../peach_core_gesture.h"

#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace peach::markdown {

enum class Edit { append, replaceOpen, reset };

struct HostStyle {
  peach_markdown_options options;
  bool naturalHeight = false, html = false;
  double estimate = 0, lead = 0;
  bool followEnd = false;
};

struct HostUpdate {
  struct Run {
    peach_markdown_run record;
    std::optional<peach_rect> imageSize;
    peach_recognizer tap = 0;
  };
  struct Block {
    uint32_t index;
    PresentationBlock record;
    std::vector<Run> runs;
    peach_recognizer taskTap = 0;
  };
  peach_node root = 0;
  uint32_t end = 0;
  size_t sealedSource = 0;
  bool changed = false;
  bool sceneChanged = false;
  std::vector<Block> blocks;
};

class Appearance;

class HostMarkdown {
 public:
  explicit HostMarkdown(peach_core* core);
  ~HostMarkdown();
  HostMarkdown(const HostMarkdown&) = delete;
  HostMarkdown& operator=(const HostMarkdown&) = delete;

  static void prefetch(std::string_view bytes, bool streaming);
  peach_status update(peach_node parent, peach_surface surface,
      std::string_view bytes, std::string_view config, Edit edit,
      bool streaming, bool full, bool taskToggle, int64_t firstRow,
      uint32_t endRow, HostUpdate& result);
  peach_status release(peach_node parent);
  peach_node naturalHeightRoot(peach_node parent) const;
  peach_status toggleTask(peach_node parent, uint32_t block, peach_markdown_task& result);
  const peach_markdown* document(peach_node parent) const;

 private:
  struct Presentation {
    uint64_t revision = 0;
    bool hasSubscriptions = false;
    std::map<peach_node, peach_recognizer> gestures;
  };
  struct Document {
    peach_markdown* value = nullptr;
    std::vector<Presentation> presented;
    std::shared_ptr<Appearance> appearance;
    uint32_t firstRow = 0, endRow = 0;
    bool naturalHeight = false, html = false;
  };

  struct Configuration;
  std::unique_ptr<Configuration> configuration_;
  peach_core* core_;
  std::map<peach_node, Document> documents_;
};

}  // namespace peach::markdown
