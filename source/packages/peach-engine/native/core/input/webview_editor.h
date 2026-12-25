#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace peach::input {

struct WebViewEditorTraits {
  uint8_t keyboardType = 0;
  uint8_t returnKeyType = 0;
  uint8_t autoCapitalize = 0;
  bool secure = false;
  bool passwordAutofill = false;
  bool autoCorrect = true;
  bool spellCheck = true;
};

struct WebViewEditorUpdate {
  bool accepted = false;
  bool showKeyboard = false;
  bool selectionChanged = false;
  uint32_t blurFrame = 0;
};

class WebViewEditor {
 public:
  WebViewEditorUpdate focus(uint32_t instance, uint32_t frame,
                            std::string_view text, int32_t start, int32_t end,
                            std::string_view inputType, std::string_view inputMode,
                            std::string_view enterKey, std::string_view capital,
                            std::string_view correct, bool spellCheck, bool gesture,
                            bool credential) {
    if (!instance || !frame || start < 0 || end < 0) return {};
    WebViewEditorUpdate result{true};
    if (frame_ && frame_ != frame) result.blurFrame = frame_;
    instance_ = instance;
    frame_ = frame;
    text_ = text;
    start_ = start;
    end_ = end;
    traits_ = {};
    if (inputMode == "decimal") traits_.keyboardType = 1;
    else if (inputMode == "numeric") traits_.keyboardType = 2;
    else if (inputMode == "tel") traits_.keyboardType = 3;
    else if (inputMode == "email") traits_.keyboardType = 4;
    else if (inputMode == "url") traits_.keyboardType = 5;
    else if (inputMode == "search") traits_.keyboardType = 6;
    else if (inputType == "email") traits_.keyboardType = 4;
    else if (inputType == "tel") traits_.keyboardType = 3;
    else if (inputType == "url") traits_.keyboardType = 5;
    else if (inputType == "number") traits_.keyboardType = 1;
    else if (inputType == "search") traits_.keyboardType = 6;
    if (enterKey == "done") traits_.returnKeyType = 1;
    else if (enterKey == "go") traits_.returnKeyType = 2;
    else if (enterKey == "next") traits_.returnKeyType = 3;
    else if (enterKey == "search") traits_.returnKeyType = 4;
    else if (enterKey == "send") traits_.returnKeyType = 5;
    // html never capitalizes or corrects these three, whatever the attributes say
    const bool literal = inputType == "email" || inputType == "url" || inputType == "password";
    if (literal || capital == "none" || capital == "off") traits_.autoCapitalize = 1;
    else if (capital == "words") traits_.autoCapitalize = 2;
    else if (capital == "characters") traits_.autoCapitalize = 3;
    traits_.secure = inputType == "password";
    traits_.passwordAutofill = traits_.secure || credential;
    const bool plain = !literal && !credential;
    traits_.autoCorrect = plain && correct != "off" && correct != "false";
    traits_.spellCheck = plain && spellCheck;
    const bool shown = hasShown(instance);
    result.showKeyboard = gesture || shown;
    if (gesture && !shown) keyboardShown_.push_back(instance);
    return result;
  }

  WebViewEditorUpdate update(uint32_t instance, uint32_t frame,
                             std::string_view text, int32_t start, int32_t end,
                             bool edited) {
    if (!frame_ || frame != frame_ || instance != instance_ || start < 0 || end < 0)
      return {};
    WebViewEditorUpdate result{true};
    result.selectionChanged = text == text_ && (start != start_ || end != end_);
    text_ = text;
    start_ = start;
    end_ = end;
    result.showKeyboard = edited && !keyboardVisible_;
    if (result.showKeyboard && !hasShown(instance)) keyboardShown_.push_back(instance);
    return result;
  }

  uint32_t blur(uint32_t instance = 0, uint32_t frame = 0) {
    if (!frame_ || (instance && instance != instance_) || (frame && frame != frame_))
      return 0;
    const uint32_t previous = frame_;
    instance_ = frame_ = 0;
    text_.clear();
    return previous;
  }

  void setKeyboardVisible(bool visible) { keyboardVisible_ = visible; }
  void retireDocument(uint32_t instance) {
    for (size_t i = 0; i < keyboardShown_.size(); ++i) {
      if (keyboardShown_[i] != instance) continue;
      keyboardShown_[i] = keyboardShown_.back();
      keyboardShown_.pop_back();
      break;
    }
  }
  uint32_t frame() const { return frame_; }
  uint32_t instance() const { return instance_; }
  const std::string& text() const { return text_; }
  int32_t start() const { return start_; }
  int32_t end() const { return end_; }
  const WebViewEditorTraits& traits() const { return traits_; }

 private:
  bool hasShown(uint32_t instance) const {
    for (const auto shown : keyboardShown_) if (shown == instance) return true;
    return false;
  }
  bool keyboardVisible_ = false;
  uint32_t instance_ = 0;
  uint32_t frame_ = 0;
  int32_t start_ = 0;
  int32_t end_ = 0;
  std::string text_;
  WebViewEditorTraits traits_;
  std::vector<uint32_t> keyboardShown_;
};

}  // namespace peach::input
