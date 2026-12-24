#pragma once

#include "../core/css/css_host.h"
#include "include/core/SkData.h"

namespace peach_paint {

// a typeface reads the sheet's own bytes and keeps them alive.
inline sk_sp<SkData> cssFontData(const peach_core_impl::CssFontSource& source) {
  using Owner = std::shared_ptr<const std::vector<uint8_t>>;
  return SkData::MakeWithProc(source.bytes.data(), source.bytes.size(),
      [](const void*, void* owner) { delete static_cast<Owner*>(owner); }, new Owner(source.owner));
}

}  // namespace peach_paint
