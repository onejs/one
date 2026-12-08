#pragma once

#include "host_markdown.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace peach::markdown {

template <class Bridge>
auto updateValue(Bridge& bridge, const HostUpdate& update) {
  auto handle = [&](uint64_t id) { return bridge.text(std::to_string(id)); };
  auto blocks = bridge.array(update.blocks.size());
  for (size_t index = 0; index < update.blocks.size(); ++index) {
    const auto& block = update.blocks[index];
    const auto& data = block.record;
    const auto interactable = [](const auto& run) { return run.record.target_len != 0; };
    auto runs = bridge.array(std::ranges::count_if(block.runs, interactable));
    size_t outIndex = 0;
    for (const auto& run : block.runs) {
      if (!interactable(run)) continue;
      const auto& runData = run.record;
      auto value = bridge.object();
      bridge.put(value, "node", handle(runData.node));
      bridge.put(value, "image", bridge.boolean(runData.image != 0));
      bridge.put(value, "target", bridge.text({runData.target, runData.target_len}));
      bridge.put(value, "tap", handle(run.tap));
      if (runData.image) {
        const std::string_view alt =
            runData.alt_len ? std::string_view(runData.alt, runData.alt_len) : std::string_view("");
        bridge.put(value, "alt", bridge.text(alt));
      }
      bridge.put(runs, outIndex++, std::move(value));
    }
    auto value = bridge.object();
    bridge.put(value, "index", bridge.number(block.index));
    bridge.put(value, "node", handle(data.node));
    bridge.put(value, "runs", std::move(runs));
    if (block.taskTap) {
      auto task = bridge.object();
      bridge.put(task, "node", handle(data.taskMarker));
      bridge.put(task, "tap", handle(block.taskTap));
      bridge.put(value, "task", std::move(task));
    }
    bridge.put(blocks, index, std::move(value));
  }
  auto value = bridge.object();
  bridge.put(value, "root", handle(update.root));
  bridge.put(value, "end", bridge.number(update.end));
  bridge.put(value, "sealedSource", bridge.number(update.sealedSource));
  bridge.put(value, "blocks", std::move(blocks));
  return value;
}

template <class Bridge>
auto taskValue(Bridge& bridge, const peach_markdown_task& task) {
  auto value = bridge.object();
  bridge.put(value, "index", bridge.number(task.index));
  bridge.put(value, "checked", bridge.boolean(task.checked != 0));
  auto text = task.text_len ? std::string_view(task.text, task.text_len) : std::string_view("");
  const auto first = text.find_first_not_of(" \t\r\n");
  text = first == std::string_view::npos ? std::string_view("") :
      text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
  bridge.put(value, "text", bridge.text(text));
  return value;
}

bool inline validInteger(double value, double low, double high) {
  return value >= low && value <= high && std::floor(value) == value;
}

}  // namespace peach::markdown
