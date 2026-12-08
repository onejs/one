#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "../core/scene_record_types.h"

namespace peach_lottie_tenant {
struct MediaIntent {
  peach_scene_media_intent_record record;
  // a marker or animation name, utf-8
  std::string name;
};
// the intents issued on the lottie leaf in `slot` after sequence `after` that its
// owner has not acknowledged, in issue order (lottie_tenant_wasm.h)
bool hasAnyIntents();
std::vector<MediaIntent> intentsAfter(int slot, uint32_t after);
}  // namespace peach_lottie_tenant

namespace peach_lottie_author {
bool afterSceneImport(const double* receipt, bool ownsPlayback);
bool applySceneIntent(int slot, const uint8_t* descriptor);
}
