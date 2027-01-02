#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace peach {

// the undo steps of a field whose text the engine holds; a uikit field keeps its own in _TextEditHistory.
// RAN, iOS 27.0: typing in one place is one step however long it takes, and backspace shrinks it. a moved
// caret, a replaced selection or a paste starts the next one
class TextHistory {
 public:
  struct Edit {
    size_t start, length;
    std::u16string original;
  };

  // text the app has set since leaves nothing to undo
  bool can(bool redo, const std::u16string& text) const { return !steps_[redo].empty() && text == text_; }

  // `with` is about to take the place of start..end
  void willReplace(const std::u16string& text, size_t start, size_t end, std::u16string_view with,
                   bool selected, bool apart = false) {
    if (text.compare(start, end - start, with) == 0) return;
    if (text != text_) {
      steps_ = {};
      typing_ = false;
      text_ = text;
    }
    text_.replace(start, end - start, with);
    auto& undo = steps_[0];
    if (reverting_) {
      steps_[!*reverting_].push_back({start, with.size(), text.substr(start, end - start)});
      typing_ = false;
      return;
    }
    steps_[1].clear();
    if (typing_ && !apart && !selected && end == undo.back().start + undo.back().length) {
      auto& last = undo.back();
      if (start < last.start) {
        last.original.insert(0, text, start, last.start - start);
        last.start = start;
      }
      last.length = start + with.size() - last.start;
      return;
    }
    if (undo.size() == 64) undo.erase(undo.begin());
    undo.push_back({start, with.size(), text.substr(start, end - start)});
    typing_ = !apart;
  }

  // the edit that takes the last step back, applied before `end`
  std::optional<Edit> begin(bool redo, const std::u16string& text) {
    if (!can(redo, text)) return {};
    auto step = std::move(steps_[redo].back());
    steps_[redo].pop_back();
    typing_ = false;
    reverting_ = redo;
    return step;
  }
  void end() { reverting_.reset(); }

 private:
  std::array<std::vector<Edit>, 2> steps_;
  std::u16string text_;
  std::optional<bool> reverting_;
  bool typing_ = false;
};

}  // namespace peach
