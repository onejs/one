#pragma once

#include "host_markdown.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace peach::markdown {

struct OwnedHostStyle {
  HostStyle style;
  std::string codeFamily;
};

template<class Reader>
bool readStyle(Reader& reader, typename Reader::Value value, OwnedHostStyle& result) {
  auto& style = result.style;
  peach_markdown_default_options(&style.options);
  // an html document takes its look from stylesheets
  if (reader.booleanProperty(value, "html").value_or(false)) {
    style.html = true;
    return true;
  }
  const auto fontSize = reader.numberProperty(value, "fontSize");
  const auto codeFontSize = reader.numberProperty(value, "codeFontSize");
  const auto family = reader.stringProperty(value, "codeFontFamily");
  if (!fontSize || !std::isfinite(*fontSize) ||
      !codeFontSize || !std::isfinite(*codeFontSize) || !family) return false;
  const auto foreground = reader.colorProperty(value, "foreground");
  const auto link = reader.colorProperty(value, "link");
  const auto codeBackground = reader.colorProperty(value, "codeBackground");
  if (!foreground || !link || !codeBackground) return false;
  style.options.font_size = *fontSize;
  style.options.code_font_size = *codeFontSize;
  result.codeFamily = std::move(*family);
  style.options.code_font_family = result.codeFamily.data();
  style.options.code_font_family_len = result.codeFamily.size();
  std::ranges::copy(*foreground, style.options.foreground);
  std::ranges::copy(*link, style.options.link);
  std::ranges::copy(*codeBackground, style.options.code_background);
  style.naturalHeight = reader.booleanProperty(value, "naturalHeight").value_or(false);
  style.estimate = reader.numberProperty(value, "estimate").value_or(0);
  style.lead = reader.numberProperty(value, "lead").value_or(0);
  style.followEnd = reader.booleanProperty(value, "followEnd").value_or(false);
  return std::isfinite(style.estimate) && std::isfinite(style.lead);
}

}  // namespace peach::markdown
