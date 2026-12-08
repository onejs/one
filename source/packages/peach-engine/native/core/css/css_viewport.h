#pragma once

#include "../style/cascade/document.h"

namespace peach_core_impl {

class CssHost;

class CssViewport {
public:
  void update(CssHost&, const peach::css::StyleDocument&, int viewport,
              const peach::css::Element* html, bool& layout, bool& transform);
  void positionBackground(CssHost&) const;
  int documentSlot() const { return html_ ? viewport_ : -1; }

private:
  peach::css::Node html_, body_, background_, overflow_;
  std::shared_ptr<const peach::css::ComputedStyle> htmlStyle_, bodyStyle_;
  int viewport_ = -1;
  bool hasImage_ = false;
};

}  // namespace peach_core_impl
