#include "../paint/text_input_visual.h"
#include "../text/word_fade_ink.h"
#include "peach_core_list.h"
#include "scene_import.h"
#include "node_paint_state.h"
#include "scene_text.h"
#include "scene_slots.h"
#include "scene_hit_record.h"
#include "input/scroll_scene.h"
#include "trace.h"
#include "paint_props_record.h"
#include "paint_style_record.h"
#include "style/gradient_style.h"
#include <algorithm>
#include <cmath>
#include <cstring>

extern "C" void peach_layout_dirty_mark(int32_t slot, int mask);

namespace {

constexpr bool isIncrementalFullEventRecord(uint16_t type) {
  return type == PEACH_SCENE_MEDIA_INTENT ||
      type == PEACH_SCENE_GRAPH_PRESENTATION ||
      type == PEACH_SCENE_LAYOUT_TRANSITION ||
      type == PEACH_SCENE_LAYOUT_ANIMATION_CONFIG;
}

constexpr bool isUnsafeRemoteRefRecord(uint16_t type) {
  return type == PEACH_SCENE_STACKING ||
      type == PEACH_SCENE_CENTERED ||
      type == PEACH_SCENE_LAYER_SHADER;
}

inline uint64_t mix64(uint64_t x) {
  x ^= x >> 30;
  x *= 0xbf58476d1ce4e5b9ULL;
  x ^= x >> 27;
  x *= 0x94d049bb133111ebULL;
  return x ^ (x >> 31);
}

inline void mixRecordDigest(uint64_t& accA, uint64_t& accB, uint16_t type,
                            const uint8_t* data, uint32_t length) {
  uint64_t h1 = mix64((uint64_t(type) << 32) ^ uint64_t(length) ^ 0x9e3779b97f4a7c15ULL);
  uint64_t h2 = mix64((uint64_t(length) << 32) ^ uint64_t(type) ^ 0xc2b2ae3d27d4eb4fULL);
  size_t i = 0;
  for (; i + 8 <= length; i += 8) {
    uint64_t word;
    std::memcpy(&word, data + i, 8);
    h1 = (h1 ^ word) * 0x9e3779b185ebca87ULL;
    h2 = (h2 + word) * 0xc2b2ae3d27d4eb4fULL;
  }
  if (i < length) {
    uint64_t tail = 0;
    std::memcpy(&tail, data + i, length - i);
    h1 = (h1 ^ tail) * 0x9e3779b185ebca87ULL;
    h2 = (h2 + tail) * 0xc2b2ae3d27d4eb4fULL;
  }
  accA += mix64(h1);
  accB ^= mix64(h2);
}

}  // namespace

namespace peach_core_scene {

int32_t validatePaintStyleImport(const uint8_t* bytes, size_t length,
                                 bool stripRemote, bool canSkipFreshFull) {
  return peach_paint_style_record::validateAndCache(bytes, length, stripRemote, canSkipFreshFull);
}

int32_t validatePaintPropsImport(const uint8_t* bytes, size_t length, bool stripDefault) {
  return peach_paint_record::validateAndCache(bytes, length, stripDefault);
}

bool validSvgPicture(const uint8_t* bytes, size_t length) {
  if (!length) return true;
  if (length < sizeof(peach_scene_svg_picture_record)) return false;
  peach_scene_svg_picture_record picture;
  std::memcpy(&picture, bytes, sizeof picture);
  if (!picture.bytes || picture.contentsOnly > 1 ||
      (picture.flags & ~(PEACH_SCENE_PICTURE_TEXT | PEACH_SCENE_PICTURE_ENCODED_IMAGES |
                         PEACH_SCENE_PICTURE_SHARED_IMAGES)) ||
      !std::isfinite(picture.dpr) || picture.dpr < 0 ||
      picture.bytes > length - sizeof picture ||
      length - sizeof picture - picture.bytes >= 8) return false;
  return std::all_of(bytes + sizeof picture + picture.bytes,
                     bytes + length, [](uint8_t byte) { return byte == 0; });
}

size_t validGuestViewSize(const uint8_t* bytes, size_t length) {
  peach_scene_guest_view_record guest;
  if (length < sizeof guest) return 0;
  std::memcpy(&guest, bytes, sizeof guest);
  const auto available = length - sizeof guest;
  if (guest.propsBytes > available || guest.styleBytes > available - guest.propsBytes)
    return 0;
  const auto used = sizeof guest + size_t(guest.propsBytes) + guest.styleBytes;
  return length - used < 8 && std::all_of(bytes + used, bytes + length, [](uint8_t byte) {
    return byte == 0;
  }) ? used : 0;
}

namespace {

template <typename T> T read(const uint8_t* bytes) {
  T result;
  std::memcpy(&result, bytes, sizeof result);
  return result;
}

using Record = ImportedRecord;

// links are still staged, so the live parent distinguishes additions from survivors.
template <typename Lookup>
bool collectChildEdits(Table& table, peach_node parent, const Record& record, const Lookup& lookup,
                      std::vector<SceneImports::Changes::ChildEdit>& edits) {
  const int parentSlot = table.resolve(parent);
  if (parentSlot < 0) return false;
  const auto& old = table.slot(parentSlot).record->children;
  auto next = old.begin();
  const auto removeUntil = [&](auto end) {
    for (; next != end; ++next) {
      const int slot = table.resolve(*next);
      if (slot < 0) return false;
      if (!table.slot(slot).record->origin) continue;
      edits.push_back({parentSlot, slot, false});
    }
    return true;
  };
  for (size_t at = 0; at < record.length; at += sizeof(peach_node)) {
    const auto child = lookup(read<peach_node>(record.bytes + at));
    if (next != old.end() && *next == child) {
      ++next;
      continue;
    }
    const int slot = table.resolve(child);
    if (slot < 0) return false;
    if (table.slot(slot).record->parent != parent) {
      edits.push_back({parentSlot, slot, true});
      continue;
    }
    const auto match = std::find(next, old.end(), child);
    if (match == old.end() || !removeUntil(match)) return false;
    ++next;
  }
  return removeUntil(old.end());
}

constexpr uint16_t kChildReference = 63;

bool finite(const double* values, size_t count) {
  return std::all_of(values, values + count, [](double value) { return std::isfinite(value); });
}

// empty when the node's transition ended
bool validLayoutTransition(const uint8_t* bytes, size_t length) {
  if (!length) return true;
  if (length != sizeof(peach_scene_layout_transition_record)) return false;
  const auto transition = read<peach_scene_layout_transition_record>(bytes);
  const uint32_t phase = transition.phase & ~uint32_t(PEACH_LAYOUT_TRANSITION_SAMPLED);
  return phase >= PEACH_LAYOUT_TRANSITION_ENTER &&
      phase <= PEACH_LAYOUT_TRANSITION_SHARED && transition.configId &&
      finite(transition.from, 4) && finite(transition.to, 4) && std::isfinite(transition.startMs);
}

bool validLayoutAnimationConfig(const uint8_t* bytes, size_t length) {
  using Header = peach_scene_layout_animation_config_record;
  using Track = peach_scene_layout_animation_track;
  using Keyframe = peach_scene_layout_animation_keyframe;
  if (length < sizeof(Header)) return false;
  const auto config = read<Header>(bytes);
  if (!config.configId || config.reserved ||
      length != sizeof config + size_t(config.trackCount) * sizeof(Track) +
          size_t(config.keyframeCount) * sizeof(Keyframe)) return false;
  for (uint32_t index = 0; index < config.trackCount; ++index) {
    const auto track = read<Track>(bytes + sizeof config + index * sizeof(Track));
    if (track.phase < PEACH_LAYOUT_TRANSITION_ENTER || track.phase > PEACH_LAYOUT_TRANSITION_EXIT ||
        track.property < PEACH_LAYOUT_ANIMATION_PROPERTY_OPACITY ||
        track.property > PEACH_LAYOUT_ANIMATION_PROPERTY_FRAME ||
        track.kind < PEACH_LAYOUT_ANIMATION_TRACK_TIMING ||
        track.kind > PEACH_LAYOUT_ANIMATION_TRACK_DURATION_SPRING ||
        track.keyframeFirst > config.keyframeCount ||
        track.keyframeCount > config.keyframeCount - track.keyframeFirst ||
        !std::isfinite(track.from) || !std::isfinite(track.to) || !finite(track.easing, 4) ||
        !(track.delay >= 0) || !(track.duration >= 0) || !std::isfinite(track.delay + track.duration) ||
        !std::isfinite(track.damping) || !std::isfinite(track.stiffness) || !std::isfinite(track.mass) ||
        !std::isfinite(track.restDisplacement) || !std::isfinite(track.restSpeed) ||
        !std::isfinite(track.initialVelocity)) return false;
  }
  const uint8_t* keyframes = bytes + sizeof config + config.trackCount * sizeof(Track);
  for (uint32_t index = 0; index < config.keyframeCount; ++index) {
    const auto keyframe = read<Keyframe>(keyframes + index * sizeof(Keyframe));
    if (!(keyframe.offset >= 0 && keyframe.offset <= 1) || !std::isfinite(keyframe.value) ||
        !finite(keyframe.easing, 4)) return false;
  }
  return true;
}

bool validRecord(const peach_scene_record& head, const Record& record) {
  if (head.flags || !head.node || !(head.node >> 32)) return false;
  switch (head.type) {
    case PEACH_SCENE_NODE: {
      if (record.length != sizeof(peach_scene_node_record)) return false;
      const auto node = read<peach_scene_node_record>(record.bytes);
      return node.kind <= PEACH_NODE_VECTOR && node.tag >= 0 &&
          (node.hostFlags & ~kNodeHostFlagsMask) == 0 && node.reserved == 0 &&
          std::isfinite(node.fabricTextEpsilon) && node.fabricTextEpsilon >= 0;
    }
    case PEACH_SCENE_CHILDREN:
      return record.length % sizeof(peach_node) == 0;
    case PEACH_SCENE_FRAME: {
      if (record.length != sizeof(peach_rect)) return false;
      const auto rect = read<peach_rect>(record.bytes);
      return std::isfinite(rect.x) && std::isfinite(rect.y) &&
          std::isfinite(rect.width) && std::isfinite(rect.height) &&
          rect.width >= 0 && rect.height >= 0;
    }
    case PEACH_SCENE_LANES: {
      if (record.length != offsetof(peach_scene_lanes_record, clipInsets) &&
          record.length != sizeof(peach_scene_lanes_record)) return false;
      peach_scene_lanes_record lanes{};
      std::memcpy(&lanes, record.bytes, record.length);
      if (record.length == sizeof lanes && !(lanes.flags & peach_scene::kOverflowClip)) return false;
      return !(lanes.flags & kRealmFlags) && std::isfinite(lanes.scrollX) &&
          std::isfinite(lanes.scrollY) && std::isfinite(lanes.zoomScale) &&
          std::isfinite(lanes.stickyHidden) && lanes.textRole <= peach_scene::kTextAttachment &&
          lanes.clipAxis <= peach_scene::ClipY && lanes.clipMode <= peach_scene::ClipBorderBox &&
          std::all_of(std::begin(lanes.clipInsets), std::end(lanes.clipInsets),
                      [](double inset) { return std::isfinite(inset); });
    }
    case PEACH_SCENE_STYLE:
    case PEACH_SCENE_ONE_TRANSFORM:
      return false;
    case PEACH_SCENE_SCROLL:
    case PEACH_SCENE_TEXT_PAINT:
    case PEACH_SCENE_IMAGE:
    case PEACH_SCENE_PAINT_STATE:
    case PEACH_SCENE_PAINT_PROPS:
    case PEACH_SCENE_PAINT_STYLE:
    case PEACH_SCENE_GLASS_PROGRAM:
    case PEACH_SCENE_SCROLL_POSITION:
    case PEACH_SCENE_HIT:
      return false;
    case PEACH_SCENE_BACKDROP_GROUP: {
      if (!record.length) return true;
      if (record.length != 13 * sizeof(double)) return false;
      const auto inputs = read<std::array<double, 13>>(record.bytes);
      return (inputs[0] == 1 || inputs[0] == 2 || inputs[0] == 3) &&
          std::all_of(inputs.begin(), inputs.end(), [](double value) { return std::isfinite(value); }) &&
          inputs[3] >= inputs[1] && inputs[4] >= inputs[2] && inputs[11] >= inputs[9] && inputs[12] >= inputs[10];
    }
    case PEACH_SCENE_LIST_ROW_PRESENTATION: {
      if (!record.length) return true;
      if (record.length != sizeof(peach_list_presentation)) return false;
      const auto row = read<peach_list_presentation>(record.bytes);
      return std::isfinite(row.offset) && row.opacity >= 0 && row.opacity <= 1 &&
          std::isfinite(row.clip) && row.horizontal <= 1 && row.clipping <= 1 &&
          std::isfinite(row.fade) && row.fade >= 0 && row.fade <= std::max(0.0, row.clip);
    }
    case PEACH_SCENE_TEXT_FADE: {
      using peach_text::WordFadeSpan;
      static_assert(sizeof(WordFadeSpan) == 16);
      if (record.length % sizeof(WordFadeSpan) || record.length > 64 * sizeof(WordFadeSpan)) return false;
      uint32_t end = 0;
      for (size_t pos = 0; pos < record.length; pos += sizeof(WordFadeSpan)) {
        const auto span = read<WordFadeSpan>(record.bytes + pos);
        if (span.start < end || span.start >= span.end || !(span.alpha >= 0 && span.alpha <= 1)) return false;
        end = span.end;
      }
      return true;
    }
    case PEACH_SCENE_CARET: {
      if (!record.length) return true;
      using peach_text_input::CaretPaint;
      // a shown clear button's font follows the caret
      if (record.length != sizeof(CaretPaint) && record.length != sizeof(CaretPaint) + sizeof(double)) return false;
      if (record.length > sizeof(CaretPaint)) {
        const auto font = read<double>(record.bytes + sizeof(CaretPaint));
        if (!(std::isfinite(font) && font > 0)) return false;
      }
      const auto caret = read<CaretPaint>(record.bytes);
      return std::all_of(caret.begin(), caret.end(), [](double value) { return std::isfinite(value); }) &&
          caret[2] >= 0 && caret[6] >= 0 && caret[6] <= 1 && caret[7] >= 0 && caret[7] <= 1;
    }
    case PEACH_SCENE_EDIT_MENU: {
      if (!record.length) return true;
      // the magnifier: touch x, the line's middle, whether it grows
      if (record.length == 3 * sizeof(double)) {
        const auto loupe = read<std::array<double, 3>>(record.bytes);
        return std::isfinite(loupe[0]) && std::isfinite(loupe[1]) && (loupe[2] == 0 || loupe[2] == 1);
      }
      // anchor rect, opens below, expanded, the bar rect it expanded from, facts
      if (record.length != 11 * sizeof(double)) return false;
      const auto menu = read<std::array<double, 11>>(record.bytes);
      return std::all_of(menu.begin(), menu.end(), [](double value) { return std::isfinite(value); }) &&
          menu[2] >= 0 && menu[3] >= 0 && menu[8] >= 0 && menu[9] >= 0 && menu[10] > 0 && menu[10] < 256;
    }
    case PEACH_SCENE_CENTERED: {
      if (!record.length) return true;
      if (record.length != sizeof(peach_scene_centered_record)) return false;
      const auto inputs = read<peach_scene_centered_record>(record.bytes);
      return std::isfinite(inputs.margin) && inputs.margin >= 0 &&
          std::isfinite(inputs.width) && inputs.width >= 0 &&
          std::isfinite(inputs.gap) && inputs.gap >= 0;
    }
    case PEACH_SCENE_SCROLL_PAINT: {
      if (record.length != sizeof(peach_scene_scroll_paint_record)) return false;
      const auto paint = read<peach_scene_scroll_paint_record>(record.bytes);
      return paint.flags < 16 && paint.fadingEdges < 4 &&
          std::isfinite(paint.pos) && std::isfinite(paint.length) &&
          std::isfinite(paint.alpha) && std::isfinite(paint.thickness) &&
          std::isfinite(paint.margin) && std::isfinite(paint.radius) &&
          std::isfinite(paint.fadingLength) && paint.length >= 0 && paint.alpha >= 0 &&
          paint.thickness >= 0 && paint.radius >= 0 && paint.fadingLength >= 0;
    }
    case PEACH_SCENE_GLASS_CONTENT: {
      if (!record.length) return true;
      if (record.length < sizeof(peach_scene_glass_content_record)) return false;
      const auto content = read<peach_scene_glass_content_record>(record.bytes);
      if (content.mode < 1 || content.mode > 3 || (content.mode == 1 && content.bytes) ||
          !std::all_of(std::begin(content.extent), std::end(content.extent), [](double value) { return std::isfinite(value); }) ||
          content.bytes > record.length - sizeof content ||
          record.length - sizeof content - content.bytes >= 8) return false;
      return std::all_of(record.bytes + sizeof content + content.bytes,
                         record.bytes + record.length, [](uint8_t byte) { return byte == 0; });
    }
    case PEACH_SCENE_LAYER_SHADER: {
      if (!record.length) return true;
      if (record.length < sizeof(peach_scene_layer_shader_record)) return false;
      const auto shader = read<peach_scene_layer_shader_record>(record.bytes);
      if (shader.sampling > 2 || (shader.flags & ~3u) != 0 || !shader.wgslBytes ||
          shader.uniformBytes < 32 || shader.uniformBytes > 65536 ||
          (shader.uniformBytes % 16) != 0)
        return false;
      const size_t payloadBytes = size_t(shader.wgslBytes) + size_t(shader.uniformBytes);
      const size_t rest = record.length - sizeof shader;
      if (payloadBytes > rest || rest - payloadBytes >= 8) return false;
      return std::all_of(record.bytes + sizeof shader + payloadBytes,
                         record.bytes + record.length, [](uint8_t byte) { return byte == 0; });
    }
    case PEACH_SCENE_SVG_PICTURE:
      return validSvgPicture(record.bytes, record.length);
    case PEACH_SCENE_BACKGROUND_IMAGES:
      return peach_style_store::validBackgroundImages({record.bytes, record.length});
    case PEACH_SCENE_TEXT: {
      if (record.length < sizeof(peach_scene_text_record)) return false;
      const auto text = read<peach_scene_text_record>(record.bytes);
      if (text.reserved || text.bytes > record.length - sizeof text ||
          record.length - sizeof text - text.bytes >= 8) return false;
      return std::all_of(record.bytes + sizeof text + text.bytes,
                         record.bytes + record.length, [](uint8_t byte) { return byte == 0; });
    }
    case PEACH_SCENE_STACKING:
      return record.length >= sizeof(peach_node) && record.length % sizeof(peach_node) == 0;
    case PEACH_SCENE_CSS_PAINT_PARENT: {
      if (!record.length) return true;
      if (record.length != sizeof(peach_scene_css_paint_parent_record)) return false;
      const auto projection = read<peach_scene_css_paint_parent_record>(record.bytes);
      return !projection.reserved && projection.zeroStacking <= 7 &&
          (projection.host != PEACH_NODE_NONE || projection.containing == PEACH_NODE_NONE);
    }
    case PEACH_SCENE_FLEX_TRANSFORM: {
      if (!record.length) return true;
      if (record.length != sizeof(peach_scene_flex_transform_record)) return false;
      const auto flex = read<peach_scene_flex_transform_record>(record.bytes);
      return std::all_of(std::begin(flex.pose), std::end(flex.pose),
                         [](double value) { return std::isfinite(value); });
    }
    case PEACH_SCENE_GLASS_GLOW: {
      if (!record.length) return true;
      if (record.length != sizeof(peach_scene_glass_glow_record)) return false;
      const auto glow = read<peach_scene_glass_glow_record>(record.bytes);
      return std::isfinite(glow.opacity) && glow.opacity >= 0 &&
          std::isfinite(glow.littleOpacity) && glow.littleOpacity >= 0 &&
          std::isfinite(glow.scale) && glow.scale >= 0 &&
          std::isfinite(glow.x) && std::isfinite(glow.y) &&
          (std::isnan(glow.cornerRadius) || (std::isfinite(glow.cornerRadius) && glow.cornerRadius >= 0));
    }
    case PEACH_SCENE_FOREGROUND_MIX: {
      if (!record.length) return true;
      if (record.length != sizeof(double)) return false;
      const auto mix = read<double>(record.bytes);
      return std::isfinite(mix) && mix >= 0 && mix <= 1;
    }
    case PEACH_SCENE_GUEST_VIEW:
      return validGuestViewSize(record.bytes, record.length) != 0;
    case PEACH_SCENE_LAYOUT_PLACEMENT: {
      if (!record.length) return true;
      if (record.length != sizeof(peach_scene_layout_placement_record)) return false;
      const auto placement = read<peach_scene_layout_placement_record>(record.bytes);
      return !placement.reserved && !(placement.mask & ~HookPlacement::kValidMask) &&
          std::all_of(std::begin(placement.values), std::end(placement.values),
                      [](double value) { return std::isfinite(value); });
    }
    case PEACH_SCENE_CONTROLLER_LAYOUT: {
      if (!record.length) return true;
      using peach_layout_style::Authored;
      constexpr size_t kLayoutBytes = (sizeof(Authored) + 7) & ~size_t(7);
      return record.length == kLayoutBytes &&
          peach_layout_style::validAuthored(read<Authored>(record.bytes)) &&
          std::all_of(record.bytes + sizeof(Authored), record.bytes + record.length,
                      [](uint8_t byte) { return byte == 0; });
    }
    case PEACH_SCENE_SHARED_LAYOUT: {
      if (record.length != sizeof(peach_scene_shared_layout_record)) return false;
      const auto layout = read<peach_scene_shared_layout_record>(record.bytes);
      return layout.slotPlusOne <= INT32_MAX && (layout.slotPlusOne || !layout.textRevision);
    }
    case PEACH_SCENE_RELEASE:
      return record.length == 0;
    case PEACH_SCENE_LAYOUT_TRANSITION:
      return validLayoutTransition(record.bytes, record.length);
    case PEACH_SCENE_LAYOUT_ANIMATION_CONFIG:
      return validLayoutAnimationConfig(record.bytes, record.length);
    case PEACH_SCENE_GRAPH_PRESENTATION: {
      if (record.length < sizeof(peach_scene_graph_presentation_record)) return false;
      const auto graph = read<peach_scene_graph_presentation_record>(record.bytes);
      const size_t rest = record.length - sizeof graph;
      if (graph.reserved[0] || graph.reserved[1] || graph.templateBytes > rest || rest - graph.templateBytes >= 8 ||
          (graph.state != PEACH_GRAPH_PRESENTATION_ACTIVE && graph.state != PEACH_GRAPH_PRESENTATION_ENDED) ||
          (graph.state == PEACH_GRAPH_PRESENTATION_ENDED) != (graph.templateBytes == 0)) return false;
      return std::all_of(record.bytes + sizeof graph + graph.templateBytes, record.bytes + record.length,
                         [](uint8_t byte) { return byte == 0; });
    }
    case PEACH_SCENE_MEDIA_INTENT: {
      if (record.length < sizeof(peach_scene_media_intent_record)) return false;
      const auto media = read<peach_scene_media_intent_record>(record.bytes);
      const size_t rest = record.length - sizeof media;
      if (media.reserved || media.nameBytes > rest || rest - media.nameBytes >= 8 ||
          !std::isfinite(media.startFrame) || !std::isfinite(media.endFrame) ||
          !std::isfinite(media.frame) || !std::isfinite(media.speed) ||
          !std::isfinite(media.width) || !std::isfinite(media.height)) return false;
      return std::all_of(record.bytes + sizeof media + media.nameBytes, record.bytes + record.length,
                         [](uint8_t byte) { return byte == 0; });
    }
    default:
      return false;
  }
}

int32_t validateRecord(const peach_scene_record& head, Record& record,
                       SceneImports::Validate validate, void* user,
                       bool canSkipFreshFull) {
  if (head.flags || !head.node || !(head.node >> 32)) return SceneImports::kValidateInvalid;
  switch (head.type) {
    case PEACH_SCENE_NODE: {
      if (record.length != sizeof(peach_scene_node_record)) return SceneImports::kValidateInvalid;
      const auto node = read<peach_scene_node_record>(record.bytes);
      return (node.kind <= PEACH_NODE_VECTOR && node.tag >= 0 &&
              (node.hostFlags & ~kNodeHostFlagsMask) == 0 && node.reserved == 0 &&
              std::isfinite(node.fabricTextEpsilon) && node.fabricTextEpsilon >= 0)
          ? 0 : SceneImports::kValidateInvalid;
    }
    case PEACH_SCENE_CHILDREN:
      return record.length % sizeof(peach_node) == 0 ? 0 : SceneImports::kValidateInvalid;
    case PEACH_SCENE_FRAME: {
      if (record.length != sizeof(peach_rect)) return SceneImports::kValidateInvalid;
      const auto rect = read<peach_rect>(record.bytes);
      return (std::isfinite(rect.x) && std::isfinite(rect.y) &&
              std::isfinite(rect.width) && std::isfinite(rect.height) &&
              rect.width >= 0 && rect.height >= 0)
          ? 0 : SceneImports::kValidateInvalid;
    }
    case PEACH_SCENE_STYLE:
    case PEACH_SCENE_ONE_TRANSFORM: {
      if (record.length % sizeof(peach_style_entry) || !validate)
        return SceneImports::kValidateInvalid;
      const int32_t res = validate(user, head.type, record.bytes, record.length, canSkipFreshFull);
      if (res < 0) return res;
      record.hint = res;
      return 0;
    }
    case PEACH_SCENE_SCROLL:
    case PEACH_SCENE_TEXT_PAINT:
    case PEACH_SCENE_IMAGE:
    case PEACH_SCENE_PAINT_STATE:
    case PEACH_SCENE_PAINT_PROPS:
    case PEACH_SCENE_PAINT_STYLE:
    case PEACH_SCENE_GLASS_PROGRAM:
    case PEACH_SCENE_CONTROLLER_ACCESSIBILITY:
    case PEACH_SCENE_HOST_METADATA:
    case PEACH_SCENE_ONE_ACCESSIBILITY:
    case PEACH_SCENE_SCROLL_POSITION: {
      if (record.length % sizeof(double) || !validate) return SceneImports::kValidateInvalid;
      const int32_t res = validate(user, head.type, record.bytes, record.length, canSkipFreshFull);
      if (res < 0) return res;
      record.hint = res;
      return 0;
    }
    case PEACH_SCENE_HIT: {
      if (record.length % sizeof(double)) return SceneImports::kValidateInvalid;
      if (record.length && !hit_packet::valid(record.bytes, record.length))
        return SceneImports::kValidateInvalid;
      return 0;
    }
    case PEACH_SCENE_GUEST_VIEW: {
      const size_t used = validGuestViewSize(record.bytes, record.length);
      if (!used) return SceneImports::kValidateInvalid;
      record.hint = static_cast<int32_t>(used);
      return 0;
    }
    default:
      return validRecord(head, record) ? 0 : SceneImports::kValidateInvalid;
  }
}

struct ApplyContext {
  Table& table;
  Txn::Apply apply;
  void* user;
  double frameEpoch = 0;
  bool freshTree = false;
  uint32_t fastFlags = 0;
  std::shared_ptr<std::vector<uint8_t>> guestSlab;
  uint32_t guestSlabOffset = 0;
};

void applyRecord(void* user, int slot, const Payload& payload, const uint8_t* bytes) {
  auto& context = *static_cast<ApplyContext*>(user);
  auto* const nodeRecord = context.table.slot(slot).record.get();
  switch (payload.type) {
    case PEACH_SCENE_GUEST_VIEW: {
      const auto guest = read<peach_scene_guest_view_record>(bytes);
      if (const auto observe = importedInputPropsObserver.commit)
        observe(payload.node, {reinterpret_cast<const char*>(bytes + sizeof guest), guest.propsBytes});
      auto& view = nodeRecord->guestView;
      if (guest.propsBytes || guest.styleBytes) {
        const size_t used = sizeof guest + size_t(guest.propsBytes) + guest.styleBytes;
        if (context.guestSlab && context.guestSlabOffset + used <= context.guestSlab->size()) {
          const uint32_t offset = context.guestSlabOffset;
          std::memcpy(context.guestSlab->data() + offset, bytes, used);
          context.guestSlabOffset = static_cast<uint32_t>(offset + used);
          view = {context.guestSlab, offset, static_cast<uint32_t>(used)};
        } else {
          auto owned = std::make_shared<std::vector<uint8_t>>(bytes, bytes + used);
          view = {std::move(owned), 0, static_cast<uint32_t>(used)};
        }
      } else {
        view.reset();
      }
      if (context.apply && !(context.fastFlags & SceneImports::kFastSkipGuestViewApply))
        context.apply(context.user, slot, payload, bytes);
      return;
    }
    case PEACH_SCENE_HIT: {
      if (context.fastFlags & SceneImports::kFastAdoptHitDirect) {
        if (payload.length) hit_packet::adopt(slot, bytes);
        else nodeRecord->hit.reset();
        return;
      }
      if (context.fastFlags & SceneImports::kFastSkipHitApply) return;
      break;
    }
    case PEACH_SCENE_NODE: {
      const auto node = read<peach_scene_node_record>(bytes);
      auto& entry = *nodeRecord;
      entry.tag = node.tag;
      entry.flags = (entry.flags & ~(kRotationUsesArrivingFrame | kImportedReactChild | kImportedOneNode)) |
          (node.hostFlags & kNodeHostRotationUsesArrivingFrame ? kRotationUsesArrivingFrame : 0u) |
          (node.hostFlags & kNodeHostReactAuthored ? kImportedReactChild : 0u) |
          (node.hostFlags & kNodeHostOne ? kImportedOneNode : 0u);
      const bool created = (payload.value & SceneImports::kNodeCreated) != 0;
      if (!created || (node.hostFlags & (kNodeHostPaper | kNodeHostAndroidLinearText |
                                         kNodeHostSvgColorUsesPaintOpacity)) ||
          node.fabricTextEpsilon != 0) {
        entry.write(kRenderer, (node.hostFlags & kNodeHostPaper) != 0 ? 1 : 0);
        entry.write(kAndroidLinearText, (node.hostFlags & kNodeHostAndroidLinearText) != 0 ? 1 : 0);
        entry.write(kSvgColorUsesPaintOpacity,
            (node.hostFlags & kNodeHostSvgColorUsesPaintOpacity) != 0 ? 1 : 0);
        entry.write(kFabricTextEpsilon, node.fabricTextEpsilon);
      }
      if ((payload.value & SceneImports::kNodeFull) && !created) {
        entry.guestView.reset();
        if (const auto observe = importedInputPropsObserver.commit) observe(payload.node, {});
        if (std::exchange(entry.hookPlacement, nullptr)) peach_layout_dirty_mark(slot, 1);
        if (std::exchange(entry.controllerLayout, nullptr)) {
          context.table.markStyle(payload.node);
          peach_layout_dirty_mark(slot, 1);
        }
        entry.write(kSharedLayoutSlot, NAN);
        entry.write(kReceivedTextLayoutRevision, NAN);
      }
      context.table.integers(slot)[peach_scene::kTag] = node.tag;
      break;
    }
    case PEACH_SCENE_FRAME: {
      const auto frame = read<peach_rect>(bytes);
      double* lanes = context.table.doubles(slot);
      lanes[peach_scene::kX] = frame.x;
      lanes[peach_scene::kY] = frame.y;
      lanes[peach_scene::kWidth] = frame.width;
      lanes[peach_scene::kHeight] = frame.height;
      ++lanes[peach_scene::kBoundsGen];
      if (!context.frameEpoch) {
        ++context.table.clocks[0];
        context.frameEpoch = context.table.clocks[7];
      }
      if (context.freshTree) nodeRecord->values[kSubtreeFrameEpoch] = context.frameEpoch;
      else context.table.markFrameSlot(slot, context.frameEpoch);
      break;
    }
    case PEACH_SCENE_SHARED_LAYOUT: {
      const auto layout = read<peach_scene_shared_layout_record>(bytes);
      auto& entry = *nodeRecord;
      entry.write(kSharedLayoutSlot, layout.slotPlusOne ? double(layout.slotPlusOne - 1) : NAN);
      entry.write(kReceivedTextLayoutRevision, layout.slotPlusOne ? double(layout.textRevision) : NAN);
      return;
    }
    case PEACH_SCENE_LAYOUT_PLACEMENT: {
      auto& placement = nodeRecord->hookPlacement;
      if (payload.length) {
        const auto placed = read<peach_scene_layout_placement_record>(bytes);
        placement = std::make_unique<HookPlacement>(HookPlacement{placed.mask, std::to_array(placed.values)});
      } else {
        placement.reset();
      }
      peach_layout_dirty_mark(slot, 1);
      break;
    }
    case PEACH_SCENE_CONTROLLER_LAYOUT: {
      using peach_layout_style::Authored;
      auto& layout = nodeRecord->controllerLayout;
      if (payload.length) {
        if (!layout) layout = std::make_unique<Authored>();
        *layout = read<Authored>(bytes);
      } else {
        layout.reset();
      }
      context.table.markStyle(payload.node);
      peach_layout_dirty_mark(slot, 1);
      break;
    }
    case PEACH_SCENE_STACKING: {
      auto& stacking = nodeRecord->stacking;
      const int previousHost = context.table.resolve(stacking.host);
      stacking.host = read<peach_node>(bytes);
      const size_t count = payload.length / sizeof(peach_node) - 1;
      if (count) {
        if (!stacking.members) stacking.members = std::make_unique<StackingRecord::Members>();
        auto& order = stacking.members->order;
        order.resize(count);
        std::memcpy(order.data(), bytes + sizeof(peach_node), count * sizeof(peach_node));
      } else if (stacking.members) {
        if (stacking.members->nodes.empty() && stacking.members->paths.empty())
          stacking.members.reset();
        else
          stacking.members->order.clear();
      }
      stacking.hasOrder = count != 0;
      if (context.apply) {
        auto applied = payload;
        applied.value = previousHost + 1;
        context.apply(context.user, slot, applied, bytes);
      }
      return;
    }
    default:
      break;
  }
  if (context.apply) context.apply(context.user, slot, payload, bytes);
}

}  // namespace

SceneImports& Table::imports() {
  if (!imports_) imports_ = std::make_unique<SceneImports>(*this);
  return *imports_;
}

std::optional<SceneImports::OwnerState> SceneImports::ownerState(uint64_t publisher, uint32_t surface) const {
  const auto found = owners_.find({publisher, surface});
  if (found == owners_.end()) return std::nullopt;
  return OwnerState{found->second.generation, found->second.root};
}

peach_node SceneImports::resolve(const peach_scene_identity& identity) const {
  const auto found = owners_.find({identity.owner.publisher, identity.owner.surface});
  if (found == owners_.end() || found->second.generation != identity.owner.generation ||
      found->second.retired) return PEACH_NODE_NONE;
  const auto node = found->second.nodes.get(identity.node);
  if (node && table_.resolve(node) >= 0) return node;
  const auto retained = found->second.retained.get(identity.node);
  return retained && table_.resolve(retained) >= 0 ? retained : PEACH_NODE_NONE;
}

peach_node SceneImports::tagged(uint64_t publisher, uint32_t surface, int32_t tag) const {
  const auto owner = owners_.find({publisher, surface});
  if (owner == owners_.end() || owner->second.retired) return PEACH_NODE_NONE;
  ensureTags(owner->second);
  const auto node = owner->second.tags.get(tag);
  const int slot = table_.resolve(node);
  return slot >= 0 && table_.integers(slot)[peach_scene::kTag] == tag
      ? node : PEACH_NODE_NONE;
}

std::vector<peach_node> SceneImports::elements(const peach_scene_owner& scope) const {
  const auto owner = owners_.find({scope.publisher, scope.surface});
  std::vector<peach_node> handles;
  if (owner == owners_.end() || owner->second.retired ||
      owner->second.generation != scope.generation) return handles;
  ensureTags(owner->second);
  handles.reserve(owner->second.tags.size());
  for (const auto& [tag, handle] : owner->second.tags.buckets()) {
    if (handle && table_.resolve(handle) >= 0 && !(table_.record(handle)->flags & kFragmentRecord))
      handles.push_back(handle);
  }
  std::sort(handles.begin(), handles.end());
  return handles;
}

std::vector<peach_node> SceneImports::scrollElements(const peach_scene_owner& scope) const {
  const auto owner = owners_.find({scope.publisher, scope.surface});
  std::vector<peach_node> handles;
  if (owner == owners_.end() || owner->second.retired ||
      owner->second.generation != scope.generation || owner->second.scrolls.empty())
    return handles;
  handles.reserve(owner->second.scrolls.size());
  for (const auto& [key, handle] : owner->second.scrolls.buckets()) {
    if (handle && table_.resolve(handle) >= 0 && !(table_.record(handle)->flags & kFragmentRecord))
      handles.push_back(handle);
  }
  std::sort(handles.begin(), handles.end());
  return handles;
}

void SceneImports::updateScrollIndex(Owner& owner, peach_node handle) const {
  const auto* rec = table_.resolve(handle) >= 0 ? table_.record(handle) : nullptr;
  if (rec && !rec->scrollConfig.empty())
    owner.scrolls.set(handle, handle);
  else
    owner.scrolls.erase(handle);
}

void SceneImports::ensureTags(const Owner& owner) const {
  if (!owner.tagsDirty) return;
  owner.tags.clear();
  owner.tags.reserve(owner.nodes.size() + owner.retained.size());
  for (const auto* group : {&owner.retained, &owner.nodes}) {
    for (const auto& [remote, local] : group->buckets()) {
      if (!local) continue;
      const int slot = table_.resolve(local);
      if (slot >= 0) owner.tags.set(table_.integers(slot)[peach_scene::kTag], local);
    }
  }
  owner.tagsDirty = false;
}

void SceneImports::indexScrolls(Owner& owner) const {
  owner.scrolls.clear();
  for (const auto* group : {&owner.retained, &owner.nodes}) {
    for (const auto& [remote, local] : group->buckets()) {
      if (!local) continue;
      const int slot = table_.resolve(local);
      if (slot >= 0) {
        const auto* rec = table_.slot(slot).record.get();
        if (rec && !rec->scrollConfig.empty())
          owner.scrolls.set(local, local);
      }
    }
  }
}

void SceneImports::retired(peach_node node) {
  if (const auto observe = importedInputPropsObserver.retire) observe(node);
  if (bulkRetiring_) return;
  const auto* record = table_.record(node);
  if (!record || !record->origin) return;
  const auto& origin = *record->origin;
  const auto owner = owners_.find({origin.owner.publisher, origin.owner.surface});
  if (owner == owners_.end() || owner->second.generation != origin.owner.generation) return;
  for (auto* group : {&owner->second.nodes, &owner->second.retained})
    if (group->get(origin.node) == node) group->erase(origin.node);
  if (!owner->second.tagsDirty && owner->second.tags.get(record->tag) == node)
    owner->second.tags.erase(record->tag);
  owner->second.scrolls.erase(node);
  if (record->read(kScrollSlotBase) > 0) peach::scroll::importedSlotBasesChanged = true;
  if (owner->second.root == node) owner->second.root = PEACH_NODE_NONE;
}

[[gnu::always_inline]] inline size_t SceneImports::packetBucket(peach_node remote) const {
  const size_t mask = packetBuckets_.size() - 1;
  size_t slot = hash(remote) & mask;
  while (packetBuckets_[slot].epoch == epoch_ &&
         packetNodes_[packetBuckets_[slot].index].remote != remote)
    slot = (slot + 1) & mask;
  return slot;
}

[[gnu::always_inline]] uint32_t SceneImports::packetNode(
    peach_node remote, const NodeHandles* oldNodes) {
  size_t slot = packetBucket(remote);
  if (packetBuckets_[slot].epoch == epoch_) return packetBuckets_[slot].index;
  if (packetNodes_.size() == packetBuckets_.size() / 2) {
    packetBuckets_.assign(packetBuckets_.size() * 2, {});
    for (uint32_t i = 0; i < packetNodes_.size(); ++i)
      packetBuckets_[packetBucket(packetNodes_[i].remote)] = {epoch_, i};
    slot = packetBucket(remote);
  }
  const auto index = uint32_t(packetNodes_.size());
  packetNodes_.push_back({remote, oldNodes ? oldNodes->get(remote) : PEACH_NODE_NONE});
  packetBuckets_[slot] = {epoch_, index};
  return index;
}

SceneImports::Result SceneImports::apply(const void* input, size_t length,
                                        Validate validate, Txn::Apply apply, void* user,
                                        Observe observe, const int32_t* exits, size_t exitCount,
                                        ClassifyLayerMotion classifyLayerMotion, bool skipNonVisual,
                                        uint32_t fastApplyFlags, bool* freshTreeOut,
                                        ApplyFreshBatch applyFresh, Reparent onReparent) {
  const auto fail = [](peach_status status, uint32_t record = kPacket,
                       uint16_t type = 0, const char* reason = nullptr) {
    return Result{status, PEACH_NODE_NONE, 0, record, {}, type, reason};
  };
  if (!input || length < sizeof(peach_scene_batch)) return fail(PEACH_E_SCHEMA, kPacket, 0, "short packet");
  const auto* bytes = static_cast<const uint8_t*>(input);
  const auto batch = read<peach_scene_batch>(bytes);
  if (batch.version != 1 || batch.bytes != length || !batch.owner.publisher ||
      !batch.owner.surface || !batch.owner.generation || !batch.sequence ||
      (batch.flags != 0 && batch.flags != PEACH_SCENE_FULL && batch.flags != PEACH_SCENE_RETIRE) ||
      batch.operations > (length - sizeof batch) / sizeof(peach_scene_record))
    return fail(PEACH_E_SCHEMA, kPacket, 0, "invalid batch header");
  const auto key = std::make_pair(batch.owner.publisher, batch.owner.surface);
  const auto found = owners_.find(key);
  const Owner empty;
  const Owner& previous = found == owners_.end() ? empty : found->second;
  const bool fresh = batch.owner.generation > previous.generation;
  if (batch.owner.generation < previous.generation ||
      (!fresh && (previous.retired || batch.sequence <= previous.sequence)))
    return fail(PEACH_E_STALE_HANDLE, kPacket, 0, "stale owner generation or sequence");
  const bool full = batch.flags == PEACH_SCENE_FULL;
  const bool retire = batch.flags == PEACH_SCENE_RETIRE;
  if ((fresh && !full && !retire) ||
      (!fresh && !full && !retire && batch.sequence != previous.sequence + 1) ||
      (retire && (batch.operations || batch.root)))
    return fail(PEACH_E_STATE, kPacket, 0,
        fresh && !full && !retire ? "delta before full packet"
            : retire ? "non-empty retire packet" : "sequence gap");

  if (++epoch_ == 0) {
    epoch_ = 1;
    std::fill(packetBuckets_.begin(), packetBuckets_.end(), PacketBucket{});
    std::fill(seenStamp_.begin(), seenStamp_.end(), 0);
    std::fill(overrideStamp_.begin(), overrideStamp_.end(), 0);
    std::fill(deltaStamp_.begin(), deltaStamp_.end(), 0);
    std::fill(parentStamp_.begin(), parentStamp_.end(), 0);
  }
  const size_t minBuckets = batch.operations > 64 ? std::max<size_t>(8, size_t(batch.operations) / 6) : 8;
  if (packetBuckets_.size() < minBuckets) {
    size_t cap = std::max<size_t>(8, packetBuckets_.size());
    while (cap < minBuckets) cap *= 2;
    packetBuckets_.assign(cap, {});
  }
  packetNodes_.clear();
  if (batch.operations > 64 && packetNodes_.capacity() < batch.operations / 8)
    packetNodes_.reserve(batch.operations / 8);
  declarations_.clear();
  parents_.clear();
  releases_.clear();
  specialFresh_.clear();
  freshNodes_.clear();
  freshKinds_.clear();
  freshChildrenRecs_.clear();
  newRetained_.clear();
  const bool freshTree = fresh && full && !retire &&
      previous.nodes.empty() && previous.retained.empty();
  const bool storeFrameInline = freshTree && (fastApplyFlags & kFastSkipCreatedFrame) != 0;
  const bool directValidate = (fastApplyFlags & kFastDirectValidate) != 0;
  // perf: a live remote display needs hit paths for scrolling but can still skip layout and guest props.
  const bool skipHitRecords = skipNonVisual && !(fastApplyFlags & kFastAdoptHitDirect);
  const bool stripRemote = (fastApplyFlags & kFastStripRemote) != 0;
  const bool nonVisualNames = (fastApplyFlags & kNonVisualNames) != 0;
  const bool trackDigests = (fastApplyFlags & kFastIncrementalFull) != 0;
  const bool trackFullDigests = full && trackDigests;
  const auto hashState = [](PacketNode& edit, const Record& record) {
    edit.digest.records |= uint64_t{1} << record.type;
    auto& part = record.type == PEACH_SCENE_LANES ? edit.digest.lanes
        : record.type == PEACH_SCENE_STYLE ? edit.digest.style : edit.digest.rest;
    mixRecordDigest(part.a, part.b, record.type, record.bytes, record.length);
  };
  const auto digestDelta = [](Owner& owner, const PacketNode& edit) {
    constexpr uint64_t lanes = uint64_t{1} << PEACH_SCENE_LANES, style = uint64_t{1} << PEACH_SCENE_STYLE;
    const uint64_t changed = edit.records & ~(uint64_t{1} << PEACH_SCENE_CHILDREN);
    const auto stored = changed ? owner.nodeDigests.find(edit.remote) : owner.nodeDigests.end();
    if (stored == owner.nodeDigests.end()) return;
    if (changed & ~(lanes | style)) {
      owner.nodeDigests.erase(stored);
      return;
    }
    if (changed & lanes) stored->second.lanes = edit.digest.lanes;
    if (changed & style) stored->second.style = edit.digest.style;
    stored->second.records |= changed;
  };
  size_t freshFrameCount = 0;
  if (freshTree && batch.operations > 64) {
    if (freshNodes_.capacity() < batch.operations / 8) freshNodes_.reserve(batch.operations / 8);
    if (freshKinds_.capacity() < batch.operations / 8) freshKinds_.reserve(batch.operations / 8);
    if (freshChildrenRecs_.capacity() < batch.operations / 24)
      freshChildrenRecs_.reserve(batch.operations / 24);
  }
  const auto* oldNodes = fresh || retire ? nullptr : &previous.nodes;
  const auto* oldRetained = fresh || retire || previous.retained.empty() ? nullptr : &previous.retained;
  peach_node lastRemote = PEACH_NODE_NONE;
  uint32_t lastNodeIndex = 0;
  const auto findPacketNode = [&](peach_node remote) -> const PacketNode* {
    if (remote == lastRemote && lastRemote != PEACH_NODE_NONE) return &packetNodes_[lastNodeIndex];
    const auto& slot = packetBuckets_[packetBucket(remote)];
    return slot.epoch == epoch_ ? &packetNodes_[slot.index] : nullptr;
  };
  const auto keepsRetained = [&](peach_node remote) {
    return (oldRetained && oldRetained->get(remote)) || newRetained_.get(remote);
  };

  auto& records = records_;
  records.clear();
  const size_t initialRecords =
      (freshTree && batch.operations > 64) ? (batch.operations / 3)
      : (fresh && full && batch.operations > 64) ? ((batch.operations * 3) / 4) : batch.operations;
  if (records.capacity() < initialRecords) records.reserve(initialRecords);
  size_t offset = sizeof batch;
  for (uint32_t index = 0; index < batch.operations; ++index) {
    if (length - offset < sizeof(peach_scene_record)) return fail(PEACH_E_SCHEMA, index, 0, "truncated record header");
    const auto head = read<peach_scene_record>(bytes + offset);
    if (head.length < sizeof head || head.length % 8 || head.length > length - offset)
      return fail(PEACH_E_SCHEMA, index, head.type, "invalid record length");
    Record record{bytes + offset + sizeof head, uint32_t(head.length - sizeof head), 0, 0, head.type};
    if (trackFullDigests && !head.flags && head.node && (head.node >> 32) &&
        head.type < kChildReference && head.type != PEACH_SCENE_CHILDREN &&
        !isIncrementalFullEventRecord(head.type)) {
      if (head.node != lastRemote || lastRemote == PEACH_NODE_NONE) {
        lastNodeIndex = packetNode(head.node, oldNodes);
        lastRemote = head.node;
      }
      auto& digestEdit = packetNodes_[lastNodeIndex];
      hashState(digestEdit, record);
      if (isUnsafeRemoteRefRecord(head.type)) digestEdit.hasUnsafeRemoteRef = true;
      else if (head.type == PEACH_SCENE_CSS_PAINT_PARENT && record.length == sizeof(peach_scene_css_paint_parent_record))
        digestEdit.cssPaintParentBytes = record.bytes;
    }
    bool fastValidated = false;
    bool skipRecord = false;
    if (fresh && full && !head.flags && head.node && (head.node >> 32)) {
      switch (head.type) {
        case PEACH_SCENE_HIT:
          skipRecord = skipHitRecords;
          break;
        case PEACH_SCENE_LAYOUT_PLACEMENT:
          if (skipNonVisual) skipRecord = true;
          break;
        case PEACH_SCENE_GUEST_VIEW:
          if (skipNonVisual) {
            bool keepGuest = false;
            if (importedInputPropsObserver.commit) {
              const size_t used = validGuestViewSize(record.bytes, record.length);
              if (!used) return fail(PEACH_E_SCHEMA, index, head.type, "invalid record payload");
              const auto guest = read<peach_scene_guest_view_record>(record.bytes);
              const std::string_view propsView(
                  reinterpret_cast<const char*>(record.bytes + sizeof guest), guest.propsBytes);
              keepGuest = !importedInputPropsObserver.wantsProps ||
                  importedInputPropsObserver.wantsProps(propsView);
            }
            if (!keepGuest) skipRecord = true;
          }
          break;
        case PEACH_SCENE_NODE: {
          if (record.length == sizeof(peach_scene_node_record)) {
            const auto node = read<peach_scene_node_record>(record.bytes);
            if (node.kind <= PEACH_NODE_VECTOR && node.tag >= 0 &&
                (node.hostFlags & ~kNodeHostFlagsMask) == 0 && node.reserved == 0 &&
                std::isfinite(node.fabricTextEpsilon) && node.fabricTextEpsilon >= 0)
              fastValidated = true;
          }
          break;
        }
        case PEACH_SCENE_CHILDREN: {
          if (record.length % sizeof(peach_node) == 0) fastValidated = true;
          break;
        }
        case PEACH_SCENE_FRAME: {
          if (record.length == sizeof(peach_rect)) {
            const auto rect = read<peach_rect>(record.bytes);
            if (std::isfinite(rect.x) && std::isfinite(rect.y) &&
                std::isfinite(rect.width) && std::isfinite(rect.height) &&
                rect.width >= 0 && rect.height >= 0)
              fastValidated = true;
          }
          break;
        }
        case PEACH_SCENE_STYLE: {
          if (record.length == 0) skipRecord = true;
          break;
        }
        case PEACH_SCENE_TEXT: {
          if (record.length < sizeof(peach_scene_text_record))
            return fail(PEACH_E_SCHEMA, index, head.type, "invalid record payload");
          const auto text = read<peach_scene_text_record>(record.bytes);
          if (text.reserved || text.bytes > record.length - sizeof text ||
              record.length - sizeof text - text.bytes >= 8)
            return fail(PEACH_E_SCHEMA, index, head.type, "invalid record payload");
          if (text.bytes == 0) {
            skipRecord = true;
          } else {
            for (size_t i = sizeof text + text.bytes; i < record.length; ++i)
              if (record.bytes[i] != 0)
                return fail(PEACH_E_SCHEMA, index, head.type, "invalid record payload");
            fastValidated = true;
          }
          break;
        }
        case PEACH_SCENE_PAINT_STATE: {
          peach_node_paint_state::Record paintState;
          if (!peach_node_paint_state::decode(record.bytes, record.length, paintState))
            return fail(PEACH_E_SCHEMA, index, head.type, "invalid record payload");
          skipRecord = peach_node_paint_state::groups(paintState) == 0;
          fastValidated = true;
          break;
        }
        case PEACH_SCENE_PAINT_STYLE: {
          if (directValidate) {
            const int32_t st = validatePaintStyleImport(
                record.bytes, record.length, stripRemote, stripRemote);
            if (st == kValidateInvalid)
              return fail(PEACH_E_SCHEMA, index, head.type, "invalid record payload");
            if (st == kValidateSkip) skipRecord = true;
            else {
              record.hint = st;
              fastValidated = true;
            }
          } else if (record.length == 6 * sizeof(uint32_t)) {
            uint32_t hdr[6];
            std::memcpy(hdr, record.bytes, sizeof hdr);
            if (hdr[0] == 1 && hdr[1] == sizeof hdr && hdr[2] == 0 &&
                hdr[3] == 0 && hdr[4] == 0 && hdr[5] == 0)
              skipRecord = true;
          }
          break;
        }
        case PEACH_SCENE_LANES: {
          constexpr size_t kBaseLanesLen = offsetof(peach_scene_lanes_record, clipInsets);
          if (record.length != kBaseLanesLen && record.length != sizeof(peach_scene_lanes_record))
            return fail(PEACH_E_SCHEMA, index, head.type, "invalid record payload");
          peach_scene_lanes_record lanes;
          std::memcpy(&lanes, record.bytes, record.length);
          const bool hasInsets = record.length == sizeof lanes;
          if ((hasInsets && !(lanes.flags & peach_scene::kOverflowClip)) ||
              (lanes.flags & kRealmFlags) || !std::isfinite(lanes.scrollX) ||
              !std::isfinite(lanes.scrollY) || !std::isfinite(lanes.zoomScale) ||
              !std::isfinite(lanes.stickyHidden) || lanes.textRole > peach_scene::kTextAttachment ||
              lanes.clipAxis > peach_scene::ClipY || lanes.clipMode > peach_scene::ClipBorderBox)
            return fail(PEACH_E_SCHEMA, index, head.type, "invalid record payload");
          if (hasInsets) {
            if (!std::isfinite(lanes.clipInsets[0]) || !std::isfinite(lanes.clipInsets[1]) ||
                !std::isfinite(lanes.clipInsets[2]) || !std::isfinite(lanes.clipInsets[3]))
              return fail(PEACH_E_SCHEMA, index, head.type, "invalid record payload");
            fastValidated = true;
          } else {
            fastValidated = true;
            if (const auto* declared = findPacketNode(head.node);
                declared && declared->has(PEACH_SCENE_NODE)) {
              const int32_t expectedFlags = declared->kind == PEACH_NODE_TEXT ? peach_scene::kTextNode
                  : declared->kind == PEACH_NODE_IMAGE ? peach_scene::kImageNode : 0;
              if ((lanes.flags & ~(peach_scene::kHoisted | peach_scene::kHoistHost)) == expectedFlags &&
                  lanes.opacity == 1.0 && lanes.shadowOpacity == 1.0 &&
                  lanes.zIndex == 0.0 && lanes.scrollX == 0.0 && lanes.scrollY == 0.0 &&
                  lanes.zoomScale == 0.0 && lanes.stickyHidden == 0.0 && lanes.textRole == 0 &&
                  lanes.clipAxis == 0) {
                if (lanes.clipMode == 0)
                  skipRecord = true;
                else if (fastApplyFlags & kFastSkipCreatedNode)
                  record.hint = kLanesClipModeOnly;
              }
            }
          }
          break;
        }
        case PEACH_SCENE_PAINT_PROPS: {
          if (record.length >= 120 && record.length <= 144) {
            if (const auto* declared = findPacketNode(head.node);
                declared && declared->has(PEACH_SCENE_NODE)) {
              uint32_t hdr[4];
              std::memcpy(hdr, record.bytes, sizeof hdr);
              constexpr uint32_t kViewField = peach_paint::paintField("view");
              constexpr uint32_t kTextField = peach_paint::paintField("text");
              constexpr uint32_t kImageField = peach_paint::paintField("image");
              constexpr uint32_t kScrollField = peach_paint::paintField("scrollview");
              constexpr uint32_t kSvgRootField = peach_paint::paintField("svg-root");
              const uint32_t expectedKind = declared->kind == PEACH_NODE_TEXT ? kTextField :
                  declared->kind == PEACH_NODE_IMAGE ? kImageField :
                  declared->kind == PEACH_NODE_SCROLL ? kScrollField :
                  declared->kind == PEACH_NODE_VECTOR ? kSvgRootField : kViewField;
              constexpr uint32_t kSideEffectWireFlags =
                  peach_paint_record::kStickyHiddenWire | peach_paint_record::kRemoveClippedWire |
                  peach_paint::kNodeRefreshHolding |
                  peach_paint::kNodeTextInput | peach_paint::kNodeHidden |
                  peach_paint::kNodeDetached | peach_paint::kNodeCssAboveInFlow;
              if (hdr[0] == 1 && hdr[1] == expectedKind && (hdr[2] & kSideEffectWireFlags) == 0 &&
                  hdr[3] >= 116 && hdr[3] <= record.length && record.length - hdr[3] < 8 &&
                  (hdr[3] == 116 || skipNonVisual)) {
                bool padZero = true;
                for (size_t i = hdr[3]; i < record.length; ++i)
                  if (record.bytes[i] != 0) { padZero = false; break; }
                bool emptyTail = false;
                if (padZero) {
                  if (hdr[3] == 116) {
                    uint32_t propKind = 0;
                    std::memcpy(&propKind, record.bytes + 112, sizeof propKind);
                    emptyTail = propKind == 0;
                  } else {
                    emptyTail = peach_paint_record::isRedundantDefaultTypeTail(
                        record.bytes + 112, hdr[3] - 112, expectedKind);
                  }
                }
                if (emptyTail) {
                  double vals[12];
                  std::memcpy(vals, record.bytes + 16, sizeof vals);
                  if (vals[0] == 0 && vals[1] == 0 && vals[2] == 0 &&
                      std::isnan(vals[3]) && std::isnan(vals[4]) &&
                      vals[5] == 0 &&
                      vals[9] == 0 && vals[10] == 0 && vals[11] == 1.0) {
                    if ((hdr[2] & ~peach_paint::kNodePromoted) == 0 &&
                        vals[6] == 0 && vals[7] == 0 && vals[8] == 0) {
                      skipRecord = true;
                    } else if (fastApplyFlags & kFastSkipCreatedNode) {
                      record.hint = kPaintPropsRevisionsOnly;
                      fastValidated = true;
                    }
                  }
                }
              }
            }
          }
          if (!skipRecord && !fastValidated && directValidate) {
            const int32_t st = validatePaintPropsImport(record.bytes, record.length, stripRemote);
            if (st == kValidateInvalid)
              return fail(PEACH_E_SCHEMA, index, head.type, "invalid record payload");
            record.hint = st;
            fastValidated = true;
          }
          break;
        }
        default:
          break;
      }
      if (skipRecord) {
        offset += head.length;
        continue;
      }
    } else if (skipNonVisual &&
               ((head.type == PEACH_SCENE_HIT && skipHitRecords) || head.type == PEACH_SCENE_LAYOUT_PLACEMENT ||
                head.type == PEACH_SCENE_CONTROLLER_ACCESSIBILITY ||
                head.type == PEACH_SCENE_HOST_METADATA ||
                head.type == PEACH_SCENE_ONE_ACCESSIBILITY || head.type == PEACH_SCENE_GUEST_VIEW)) {
      if (head.flags || !head.node || !(head.node >> 32))
        return fail(PEACH_E_SCHEMA, index, head.type, "invalid record payload");
      bool keepGuest = false;
      if (head.type == PEACH_SCENE_GUEST_VIEW && importedInputPropsObserver.commit) {
        const size_t used = validGuestViewSize(record.bytes, record.length);
        if (!used) return fail(PEACH_E_SCHEMA, index, head.type, "invalid record payload");
        const auto guest = read<peach_scene_guest_view_record>(record.bytes);
        const std::string_view propsView(
            reinterpret_cast<const char*>(record.bytes + sizeof guest), guest.propsBytes);
        keepGuest =
            (!fresh && (!importedInputPropsObserver.hasAny || importedInputPropsObserver.hasAny())) ||
            !importedInputPropsObserver.wantsProps || importedInputPropsObserver.wantsProps(propsView);
      }
      if (!keepGuest) {
        offset += head.length;
        continue;
      }
    }
    if (head.type >= kChildReference)
      return fail(PEACH_E_SCHEMA, index, head.type, "invalid record payload");
    if (!fastValidated) {
      const int32_t validStatus = validateRecord(head, record, validate, user, fresh && full);
      if (validStatus == kValidateInvalid)
        return fail(PEACH_E_SCHEMA, index, head.type, "invalid record payload");
      if (validStatus == kValidateSkip) {
        offset += head.length;
        continue;
      }
    }
    if (head.node == lastRemote && lastRemote != PEACH_NODE_NONE) {
      record.nodeIndex = lastNodeIndex;
    } else {
      lastNodeIndex = packetNode(head.node, oldNodes);
      lastRemote = head.node;
      record.nodeIndex = lastNodeIndex;
    }
    auto& edit = packetNodes_[record.nodeIndex];
    // a batch root carries every config its transitions name, and a node every
    // media intent issued since the last publish
    const bool repeated = edit.has(head.type) &&
        head.type != PEACH_SCENE_LAYOUT_ANIMATION_CONFIG && head.type != PEACH_SCENE_MEDIA_INTENT;
    if (repeated || (head.type == PEACH_SCENE_RELEASE && full))
      return fail(PEACH_E_SCHEMA, index, head.type, repeated ? "duplicate record" : "release in full packet");
    edit.records |= uint64_t{1} << head.type;
    if (freshTree) {
      if (head.type == PEACH_SCENE_FRAME && storeFrameInline) {
        edit.frameBytes = record.bytes;
        ++freshFrameCount;
        offset += head.length;
        continue;
      }
      if (head.type == PEACH_SCENE_NODE) {
        edit.nodeBytes = record.bytes;
        const auto nodeRec = read<peach_scene_node_record>(record.bytes);
        edit.kind = static_cast<uint8_t>(nodeRec.kind);
        freshNodes_.push_back(record.nodeIndex);
        freshKinds_.push_back(edit.kind);
        offset += head.length;
        continue;
      }
      if (head.type == PEACH_SCENE_CHILDREN) {
        if (record.length != 0)
          freshChildrenRecs_.push_back({record.bytes, record.length, record.nodeIndex});
        offset += head.length;
        continue;
      }
      const uint32_t recIndex = uint32_t(records.size());
      if (head.type == PEACH_SCENE_CSS_PAINT_PARENT ||
          head.type == PEACH_SCENE_SCROLL ||
          head.type == PEACH_SCENE_SCROLL_POSITION ||
          head.type == PEACH_SCENE_GUEST_VIEW)
        specialFresh_.push_back(recIndex);
      records.push_back(record);
      offset += head.length;
      continue;
    }
    if (fresh && full && head.type == PEACH_SCENE_CHILDREN && record.length == 0) {
      offset += head.length;
      continue;
    }
    const uint32_t recIndex = uint32_t(records.size());
    if (head.type == PEACH_SCENE_NODE) {
      declarations_.push_back(recIndex);
      const auto nodeRec = read<peach_scene_node_record>(record.bytes);
      edit.kind = static_cast<uint8_t>(nodeRec.kind);
    }
    if (head.type == PEACH_SCENE_CHILDREN) {
      if (!fresh && oldNodes && !oldRetained) {
        const auto* stored = table_.record(edit.old);
        if (stored &&
            stored->children.size() >= record.length / sizeof(peach_node)) {
          size_t at = 0;
          record.unchanged = std::all_of(stored->children.begin(), stored->children.end(),
              [&](peach_node child) {
                if (at < record.length && oldNodes->get(read<peach_node>(record.bytes + at)) == child) {
                  at += sizeof(peach_node);
                  return true;
                }
                const auto* attachment = table_.record(child);
                return attachment && !attachment->origin;
              }) && at == record.length;
        }
      }
      if (!record.unchanged) parents_.push_back(recIndex);
    } else if (fresh && full) {
      if (head.type == PEACH_SCENE_CSS_PAINT_PARENT ||
          head.type == PEACH_SCENE_SCROLL ||
          head.type == PEACH_SCENE_SCROLL_POSITION ||
          head.type == PEACH_SCENE_GUEST_VIEW)
        specialFresh_.push_back(recIndex);
    } else if (!full && head.type == PEACH_SCENE_TEXT && table_.resolve(edit.old) >= 0) {
      const auto text = read<peach_scene_text_record>(record.bytes);
      record.unchanged = sceneText(table_.resolve(edit.old)) ==
          std::string_view(reinterpret_cast<const char*>(record.bytes + sizeof text), text.bytes);
    } else if (!full && head.type == PEACH_SCENE_FRAME && table_.resolve(edit.old) >= 0) {
      const int slot = table_.resolve(edit.old);
      const auto frame = read<peach_rect>(record.bytes);
      const double* lanes = table_.doubles(slot);
      if (lanes[peach_scene::kX] == frame.x && lanes[peach_scene::kY] == frame.y &&
          lanes[peach_scene::kWidth] == frame.width && lanes[peach_scene::kHeight] == frame.height) {
        record.unchanged = true;
      } else if (lanes[peach_scene::kWidth] == frame.width && lanes[peach_scene::kHeight] == frame.height) {
        edit.positionOnlyFrame = true;
      }
    } else if (!full && head.type == PEACH_SCENE_LAYOUT_PLACEMENT && record.length && edit.old) {
      const auto* stored = table_.record(edit.old);
      if (stored && stored->hookPlacement) {
        const auto placed = read<peach_scene_layout_placement_record>(record.bytes);
        const auto& prev = *stored->hookPlacement;
        if (placed.mask == prev.mask &&
            placed.values[1] == prev.values[1] &&
            placed.values[3] == prev.values[3] &&
            placed.values[4] == prev.values[4]) {
          if (placed.values[0] == prev.values[0] && placed.values[2] == prev.values[2])
            record.unchanged = true;
          else
            record.positionOnly = true;
        }
      }
    }
    if (head.type == PEACH_SCENE_RELEASE) releases_.push_back(recIndex);
    records.push_back(record);
    offset += head.length;
  }
  if (offset != length) return fail(PEACH_E_SCHEMA);
  for (uint32_t i : releases_)
    if (packetNodes_[records[i].nodeIndex].has(PEACH_SCENE_NODE)) return fail(PEACH_E_SCHEMA, i);

  const bool topologyChanged = full || retire || !declarations_.empty() || !freshNodes_.empty() ||
      !parents_.empty() || !freshChildrenRecs_.empty() || !releases_.empty();
  const bool deltaTopology = topologyChanged && !fresh && !full && !retire;
  const auto removed = [&](peach_node remote) {
    const auto* edit = findPacketNode(remote);
    return edit ? edit->has(PEACH_SCENE_RELEASE) || (full && !edit->has(PEACH_SCENE_NODE)) : full;
  };
  const auto owns = [&](const peach_scene_identity& identity) {
    return identity.owner.publisher == batch.owner.publisher &&
        identity.owner.surface == batch.owner.surface &&
        identity.owner.generation == batch.owner.generation;
  };
  const auto visitImportedChildren = [&](peach_node node, const auto& visit) -> peach_status {
    const auto* record = table_.record(node);
    if (!record) return PEACH_E_STALE_HANDLE;
    for (peach_node child : record->children) {
      const auto* entry = table_.record(child);
      if (!entry) return PEACH_E_STATE;
      if (!entry->origin) continue;
      if (!owns(*entry->origin)) return PEACH_E_STATE;
      if (const auto status = visit(child, entry->origin->node); status != PEACH_OK) return status;
    }
    return PEACH_OK;
  };
  std::vector<int> exiting;
  if (!fresh && !retire && topologyChanged && exitCount) {
    ensureTags(previous);
    std::vector<peach_node> subtree;
    for (size_t index = 0; index < exitCount; ++index) {
      const auto handle = previous.tags.get(exits[index]);
      if (!handle) continue;
      const auto* root = table_.record(handle);
      if (!root || !root->origin || !removed(root->origin->node) ||
          keepsRetained(root->origin->node)) continue;
      exiting.push_back(table_.resolve(handle));
      subtree.push_back(handle);
      while (!subtree.empty()) {
        const peach_node handle = subtree.back();
        subtree.pop_back();
        const auto* node = table_.record(handle);
        if (!node || !node->origin || !removed(node->origin->node) ||
            keepsRetained(node->origin->node)) continue;
        newRetained_.set(node->origin->node, handle);
        const auto status = visitImportedChildren(handle, [&](peach_node child, peach_node) {
          subtree.push_back(child);
          return PEACH_OK;
        });
        if (status != PEACH_OK) return fail(status);
      }
    }
  }
  Txn txn(table_, kSceneSurface);
  // the staged packet stays pinned through this synchronous commit.
  txn.packet_ = bytes;
  const auto abandon = [&](peach_status status, uint32_t record = kPacket) {
    txn.abandon();
    return fail(status, record);
  };
  const auto index = [&](const Record& record) { return uint32_t(&record - records.data()); };
  const bool hasRetained = oldRetained || !newRetained_.empty();
  const bool incrementalTags = deltaTopology && !hasRetained && !previous.tagsDirty;
  std::vector<std::pair<int32_t, peach_node>> removedTags;
  std::vector<peach_node> retaggedNodes;
  size_t addedCount = 0;
  const bool canIncrementalFull = trackFullDigests && !fresh && !hasRetained &&
      !previous.nodeDigests.empty();
  bool incrementalFull = false;
  if (freshTree) {
    const size_t freshCount = freshNodes_.size();
    if (freshCount) {
      freshNodeHandles_.resize(freshCount);
      txn.createFreshBatch(freshKinds_.data(), freshCount, freshNodeHandles_.data());
      const Slot* const slotsData = table_.slotsData();
      const uint32_t* const nodeIndices = freshNodes_.data();
      const peach_node* const createdHandles = freshNodeHandles_.data();
      for (size_t i = 0; i < freshCount; ++i) {
        auto& edit = packetNodes_[nodeIndices[i]];
        const peach_node target = createdHandles[i];
        slotsData[static_cast<uint32_t>(target)].record->origin.emplace(
            peach_scene_identity{batch.owner, edit.remote});
        edit.added = target;
      }
      addedCount = freshCount;
    }
  } else {
  if (!declarations_.empty()) {
    size_t missing = 0;
    if (fresh) {
      missing = declarations_.size();
    } else {
      for (uint32_t i : declarations_)
        if (table_.resolve(packetNodes_[records[i].nodeIndex].old) < 0) ++missing;
    }
    if (missing) {
      txn.reserve(missing);
      txn.created_.reserve(missing);
    }
  }
  txn.payloads_.entries.reserve(records.size());
  if (!parents_.empty() || !releases_.empty()) {
    size_t estimatedCommands = releases_.size();
    for (uint32_t i : parents_) estimatedCommands += records[i].length / sizeof(peach_node);
    txn.commands_.reserve(estimatedCommands);
  }
  for (uint32_t i : declarations_) {
    const auto& record = records[i];
    auto& edit = packetNodes_[record.nodeIndex];
    const auto node = read<peach_scene_node_record>(record.bytes);
    peach_node target = edit.old;
    const int slot = fresh ? -1 : table_.resolve(target);
    if (slot < 0) {
      if (target && !full) return abandon(PEACH_E_STALE_HANDLE, i);
      const auto status = txn.create(static_cast<peach_node_kind>(node.kind), &target);
      if (status != PEACH_OK) return abandon(status, i);
      table_.slot(static_cast<uint32_t>(target)).record->origin.emplace(
          peach_scene_identity{batch.owner, edit.remote});
      edit.added = target;
      ++addedCount;
    } else {
      if (table_.slot(slot).kind != node.kind) return abandon(PEACH_E_SCHEMA, i);
      if (incrementalTags) {
        const int32_t oldTag = table_.integers(slot)[peach_scene::kTag];
        if (oldTag != node.tag) {
          removedTags.emplace_back(oldTag, target);
          retaggedNodes.push_back(target);
        }
      }
    }
  }
  if (canIncrementalFull) {
    const auto resolveExisting = [&](peach_node remote) -> peach_node {
      if (const auto* e = findPacketNode(remote)) {
        if (e->has(PEACH_SCENE_RELEASE) || !e->has(PEACH_SCENE_NODE) || e->added)
          return PEACH_NODE_NONE;
        return e->old && table_.resolve(e->old) >= 0 ? e->old : PEACH_NODE_NONE;
      }
      return PEACH_NODE_NONE;
    };
    const peach_node candidateRoot = batch.root ? resolveExisting(batch.root) : PEACH_NODE_NONE;
    if (candidateRoot && candidateRoot == previous.root) {
      incrementalFull = true;
      for (uint32_t i : declarations_) {
        auto& edit = packetNodes_[records[i].nodeIndex];
        if (edit.added || edit.hasUnsafeRemoteRef || !edit.old || table_.resolve(edit.old) < 0)
          continue;
        const auto prevIt = previous.nodeDigests.find(edit.remote);
        if (prevIt == previous.nodeDigests.end() || !prevIt->second.sameRest(edit.digest))
          continue;
        if (edit.cssPaintParentBytes) {
          const auto proj = read<peach_scene_css_paint_parent_record>(edit.cssPaintParentBytes);
          if ((proj.host && resolveExisting(proj.host) != oldNodes->get(proj.host)) ||
              (proj.containing && resolveExisting(proj.containing) != oldNodes->get(proj.containing)))
            continue;
        }
        edit.stateUnchanged = prevIt->second == edit.digest;
        edit.restUnchanged = !edit.stateUnchanged;
        records[i].unchanged = 1;
      }
    }
  }
  for (uint32_t i : declarations_) {
    const auto& record = records[i];
    const auto& edit = packetNodes_[record.nodeIndex];
    if (edit.stateUnchanged || edit.restUnchanged) continue;
    const peach_node target = edit.added ? edit.added : edit.old;
    const int slot = edit.added ? -1 : table_.resolve(target);
    const uint32_t payloadFlags = (full ? kNodeFull : 0) | (edit.added ? kNodeCreated : 0) |
        (edit.has(PEACH_SCENE_PAINT_PROPS) ? kNodeHasPaintProps : 0);
    const auto status = (slot < 0 || table_.slot(slot).surface == kSceneSurface)
        ? txn.stagePayloadVerified(PEACH_SCENE_NODE, target, payloadFlags,
                                   record.bytes, record.length, true)
        : txn.stagePayload(PEACH_SCENE_NODE, target, payloadFlags,
                           record.bytes, record.length, true);
    if (status != PEACH_OK) return abandon(status, i);
  }
  }
  const auto active = [&](const PacketNode& edit) {
    if (edit.has(PEACH_SCENE_RELEASE) || (full && !edit.has(PEACH_SCENE_NODE)))
      return PEACH_NODE_NONE;
    return edit.added ? edit.added : edit.old;
  };
  const bool digestNewNodes = deltaTopology && addedCount && !hasRetained &&
      skipNonVisual && stripRemote && trackDigests;
  const auto lookupNode = [&](peach_node remote) -> peach_node {
    if (const auto* edit = findPacketNode(remote)) return active(*edit);
    return !full && oldNodes ? oldNodes->get(remote) : PEACH_NODE_NONE;
  };
  const auto live = [&](peach_node handle) {
    return !handle || table_.resolve(handle) < 0 ? PEACH_NODE_NONE : handle;
  };
  const auto local = [&](peach_node remote) { return live(lookupNode(remote)); };
  const peach_node root = batch.root ? local(batch.root) : PEACH_NODE_NONE;
  if (batch.root && !root) return abandon(PEACH_E_STALE_HANDLE);
  const bool fastDelta = deltaTopology && !hasRetained && root && root == previous.root;
  const bool trackResolvedChildren = topologyChanged && !fastDelta;
  if (trackResolvedChildren) {
    resolvedChildren_.clear();
    if (freshTree && resolvedChildren_.capacity() < freshNodes_.size())
      resolvedChildren_.reserve(freshNodes_.size());
    const size_t cap = table_.capacity();
    if (overrideStamp_.size() < cap) {
      overrideStamp_.resize(cap, 0);
      overrideSpan_.resize(cap, {0, 0});
    }
  }
  for (uint32_t i : parents_) {
    const auto& edit = packetNodes_[records[i].nodeIndex];
    if (edit.added) continue;
    const auto handle = live(active(edit));
    if (!handle) return abandon(PEACH_E_STALE_HANDLE, i);
    const auto status = visitImportedChildren(handle, [&](peach_node child, peach_node remote) {
      return keepsRetained(remote) ? PEACH_OK : txn.remove(child);
    });
    if (status != PEACH_OK) return abandon(status, i);
  }
  if (full && !fresh) {
    // a recorded fresh full packet omits empty PEACH_SCENE_CHILDREN records on leaves;
    // replaying it onto an existing generation clears any surviving children on those nodes.
    for (uint32_t i : declarations_) {
      const auto& edit = packetNodes_[records[i].nodeIndex];
      if (edit.added || edit.has(PEACH_SCENE_CHILDREN)) continue;
      const auto handle = live(active(edit));
      if (!handle) return abandon(PEACH_E_STALE_HANDLE, i);
      const auto status = visitImportedChildren(handle, [&](peach_node child, peach_node remote) {
        return keepsRetained(remote) ? PEACH_OK : txn.remove(child);
      });
      if (status != PEACH_OK) return abandon(status, i);
      if (trackResolvedChildren) {
        const int parentSlot = table_.resolve(handle);
        overrideStamp_[parentSlot] = epoch_;
        overrideSpan_[parentSlot] = {0, 0};
      }
    }
  }
  std::vector<peach_node> scrollUpdates;
  std::vector<std::pair<int, peach_node>> reparented;
  size_t totalGuestBytes = 0;
  size_t freshPayloads = freshNodes_.size();
  if (freshTree) {
    if (freshNodes_.size() != packetNodes_.size()) {
      for (const auto& record : records) {
        if (!packetNodes_[record.nodeIndex].added)
          return abandon(PEACH_E_STALE_HANDLE, index(record));
      }
      for (const auto& edit : packetNodes_) {
        if (!edit.added) return abandon(PEACH_E_STALE_HANDLE);
      }
    }
    freshParents_.clear();
    if (freshParents_.capacity() < freshChildrenRecs_.size())
      freshParents_.reserve(freshChildrenRecs_.size());
    for (const auto& childRec : freshChildrenRecs_) {
      const peach_node node = packetNodes_[childRec.nodeIndex].added;
      const int parentSlot = static_cast<int32_t>(node);
      const uint32_t childStart = uint32_t(resolvedChildren_.size());
      for (size_t at = 0; at < childRec.length; at += sizeof(peach_node)) {
        const auto remote = read<peach_node>(childRec.bytes + at);
        const auto& bucket = packetBuckets_[packetBucket(remote)];
        if (bucket.epoch != epoch_) return abandon(PEACH_E_STATE);
        auto& edit = packetNodes_[bucket.index];
        if (!edit.added || edit.has(kChildReference)) return abandon(PEACH_E_STATE);
        edit.records |= uint64_t{1} << kChildReference;
        resolvedChildren_.push_back(static_cast<int32_t>(edit.added));
      }
      overrideStamp_[parentSlot] = epoch_;
      const uint32_t childCount = uint32_t(resolvedChildren_.size()) - childStart;
      overrideSpan_[parentSlot] = {childStart, childCount};
      if (childCount) freshParents_.push_back(parentSlot);
    }
    for (uint32_t i : specialFresh_) {
      const auto& record = records[i];
      const uint16_t type = record.type;
      const peach_node node = packetNodes_[record.nodeIndex].added;
      if (type == PEACH_SCENE_CSS_PAINT_PARENT && record.length) {
        const auto projection = read<peach_scene_css_paint_parent_record>(record.bytes);
        if ((projection.host && !local(projection.host)) ||
            (projection.containing && !local(projection.containing)))
          return abandon(PEACH_E_STALE_HANDLE, i);
      } else if (type == PEACH_SCENE_SCROLL || type == PEACH_SCENE_SCROLL_POSITION) {
        scrollUpdates.push_back(node);
      } else if (type == PEACH_SCENE_GUEST_VIEW &&
                 record.hint > static_cast<int32_t>(sizeof(peach_scene_guest_view_record))) {
        totalGuestBytes += static_cast<size_t>(record.hint);
      }
    }
    freshPayloads = records.size() + freshNodes_.size() + freshFrameCount;
  } else {
  for (auto& record : records) {
    const uint16_t type = record.type;
    if (type == PEACH_SCENE_RELEASE) continue;
    auto& nodeEdit = packetNodes_[record.nodeIndex];
    if (nodeEdit.added ? digestNewNodes && type != PEACH_SCENE_CHILDREN && !isIncrementalFullEventRecord(type)
                       : !full && (type == PEACH_SCENE_LANES || type == PEACH_SCENE_STYLE))
      hashState(nodeEdit, record);
    if (type == PEACH_SCENE_NODE) continue;
    if ((nodeEdit.stateUnchanged ||
         (nodeEdit.restUnchanged && type != PEACH_SCENE_LANES && type != PEACH_SCENE_STYLE)) &&
        type != PEACH_SCENE_CHILDREN && !isIncrementalFullEventRecord(type)) {
      record.unchanged = 1;
      continue;
    }
    const peach_node candidate = active(nodeEdit);
    const int nodeSlot = candidate ? table_.resolve(candidate) : -1;
    if (nodeSlot < 0) return abandon(PEACH_E_STALE_HANDLE, index(record));
    const peach_node node = candidate;
    const bool nodeVerified = table_.slot(nodeSlot).surface == kSceneSurface;
    if (type == PEACH_SCENE_CHILDREN) {
      peach_node previousChild = PEACH_NODE_NONE;
      bool prevChildVerified = true;
      const int parentSlot = nodeSlot;
      const bool recordResolved = trackResolvedChildren && !record.unchanged;
      const uint32_t childStart = recordResolved ? uint32_t(resolvedChildren_.size()) : 0;
      for (size_t at = 0; at < record.length; at += sizeof(peach_node)) {
        const auto remote = read<peach_node>(record.bytes + at);
        auto& edit = packetNodes_[packetNode(remote, oldNodes)];
        const auto childCand = active(edit);
        const int childSlot = childCand ? table_.resolve(childCand) : -1;
        if (childSlot < 0 || edit.has(kChildReference)) return abandon(PEACH_E_STATE, index(record));
        const auto child = childCand;
        edit.records |= uint64_t{1} << kChildReference;
        if (record.unchanged) continue;
        if (recordResolved) resolvedChildren_.push_back(childSlot);
        if (edit.old && table_.slot(childSlot).record->parent != node)
          reparented.emplace_back(childSlot, child);
        const bool childVerified = table_.slot(childSlot).surface == kSceneSurface;
        const auto status = (nodeVerified && childVerified && prevChildVerified)
            ? txn.insertAfterVerified(node, child, previousChild)
            : txn.insertAfter(node, child, previousChild);
        if (status != PEACH_OK) return abandon(status, index(record));
        previousChild = child;
        prevChildVerified = childVerified;
      }
      if (recordResolved) {
        overrideStamp_[parentSlot] = epoch_;
        overrideSpan_[parentSlot] = {childStart, uint32_t(resolvedChildren_.size()) - childStart};
      }
    } else if (record.unchanged) {
      continue;
    } else if (type == PEACH_SCENE_STACKING) {
      // the author's handles become this table's; a member that left the tree drops out
      std::vector<peach_node> stacking;
      for (size_t at = 0; at < record.length; at += sizeof(peach_node)) {
        const auto remote = read<peach_node>(record.bytes + at);
        const auto member = remote ? local(remote) : PEACH_NODE_NONE;
        if (!at || member) stacking.push_back(member);
      }
      const auto status = txn.payload(type, node, 0, stacking.data(), stacking.size() * sizeof(peach_node));
      if (status != PEACH_OK) return abandon(status, index(record));
    } else if (type == PEACH_SCENE_CSS_PAINT_PARENT && record.length) {
      auto projection = read<peach_scene_css_paint_parent_record>(record.bytes);
      const auto host = projection.host ? local(projection.host) : PEACH_NODE_NONE;
      const auto containing = projection.containing ? local(projection.containing) : PEACH_NODE_NONE;
      if ((projection.host && !host) || (projection.containing && !containing))
        return abandon(PEACH_E_STALE_HANDLE, index(record));
      projection.host = host;
      projection.containing = containing;
      const auto status = txn.payload(type, node, 0, &projection, sizeof projection);
      if (status != PEACH_OK) return abandon(status, index(record));
    } else if (type == PEACH_SCENE_CENTERED && record.length) {
      auto inputs = read<peach_scene_centered_record>(record.bytes);
      inputs.leading = local(inputs.leading);
      inputs.trailing = local(inputs.trailing);
      const auto status = txn.payload(type, node, 0, &inputs, sizeof inputs);
      if (status != PEACH_OK) return abandon(status, index(record));
    } else if (type == PEACH_SCENE_LAYER_SHADER && record.length) {
      auto header = read<peach_scene_layer_shader_record>(record.bytes);
      if (header.contentNode) {
        header.contentNode = local(header.contentNode);
        std::vector<uint8_t> copy(record.bytes, record.bytes + record.length);
        std::memcpy(copy.data(), &header, sizeof header);
        const auto status = txn.payload(type, node, 0, copy.data(), copy.size());
        if (status != PEACH_OK) return abandon(status, index(record));
      } else {
        const auto status = nodeVerified
            ? txn.stagePayloadVerified(type, node, record.hint, record.bytes, record.length, true)
            : txn.stagePayload(type, node, record.hint, record.bytes, record.length, true);
        if (status != PEACH_OK) return abandon(status, index(record));
      }
    } else {
      if (type == PEACH_SCENE_SCROLL || type == PEACH_SCENE_SCROLL_POSITION)
        scrollUpdates.push_back(node);
      else if (type == PEACH_SCENE_GUEST_VIEW &&
               record.hint > static_cast<int32_t>(sizeof(peach_scene_guest_view_record)))
        totalGuestBytes += static_cast<size_t>(record.hint);
      const auto status = nodeVerified
          ? txn.stagePayloadVerified(type, node, record.hint, record.bytes, record.length, true)
          : txn.stagePayload(type, node, record.hint, record.bytes, record.length, true);
      if (status != PEACH_OK) return abandon(status, index(record));
    }
  }
  }
  std::shared_ptr<std::vector<uint8_t>> guestSlab;
  if (totalGuestBytes > 0) {
    guestSlab = std::make_shared<std::vector<uint8_t>>();
    guestSlab->resize(totalGuestBytes);
  }
  ApplyContext context{table_, apply, user, 0, freshTree, fastApplyFlags, std::move(guestSlab), 0};
  if (freshTreeOut) *freshTreeOut = freshTree;
  const auto commit = [&] {
    if (freshTree) {
      const int rootSlot = root ? static_cast<int32_t>(root) : -1;
      const auto res = txn.commitFreshTree(
          rootSlot, overrideStamp_, epoch_, overrideSpan_, resolvedChildren_, freshParents_,
          nullptr, nullptr, freshPayloads,
          (fastApplyFlags & kFastSkipFreshOnChildren) != 0,
          (fastApplyFlags & kFastSkipFreshAuthoredChildren) != 0);
      if (res != PEACH_OK) return res;
      constexpr uint32_t kFreshNodeFlags = kNodeFull | kNodeCreated;
      double frameEpoch = 0;
      if (freshFrameCount) {
        ++table_.clocks[0];
        frameEpoch = table_.clocks[7];
        context.frameEpoch = frameEpoch;
      }
      freshNodeHandles_.resize(packetNodes_.size());
      peach_node* const handlesData = freshNodeHandles_.data();
      if ((fastApplyFlags & kFastSkipCreatedNode) && !freshNodes_.empty()) {
        const Slot* const slotsBase = table_.slotsData();
        int32_t* const intsBase = table_.integers(0);
        double* const doublesBase = table_.doubles(0);
        auto* const factsBase = peach_paint::paintNodeFacts.data();
        for (uint32_t nodeIdx : freshNodes_) {
          const auto& edit = packetNodes_[nodeIdx];
          const peach_node nodeHandle = edit.added;
          handlesData[nodeIdx] = nodeHandle;
          const int slot = static_cast<int32_t>(nodeHandle);
          const auto node = read<peach_scene_node_record>(edit.nodeBytes);
          auto& entry = *slotsBase[slot].record;
          entry.tag = node.tag;
          entry.flags = (entry.flags & ~(kRotationUsesArrivingFrame | kImportedReactChild | kImportedOneNode)) |
              (node.hostFlags & kNodeHostRotationUsesArrivingFrame ? kRotationUsesArrivingFrame : 0u) |
              (node.hostFlags & kNodeHostReactAuthored ? kImportedReactChild : 0u) |
              (node.hostFlags & kNodeHostOne ? kImportedOneNode : 0u) |
              (node.kind == PEACH_NODE_TEXT ? kTextHostRecord : 0u);
          if (__builtin_expect((node.hostFlags & (kNodeHostPaper | kNodeHostAndroidLinearText |
                                 kNodeHostSvgColorUsesPaintOpacity)) ||
              node.fabricTextEpsilon != 0, 0)) {
            entry.write(kRenderer, (node.hostFlags & kNodeHostPaper) != 0 ? 1 : 0);
            entry.write(kAndroidLinearText, (node.hostFlags & kNodeHostAndroidLinearText) != 0 ? 1 : 0);
            entry.write(kSvgColorUsesPaintOpacity,
                (node.hostFlags & kNodeHostSvgColorUsesPaintOpacity) != 0 ? 1 : 0);
            entry.write(kFabricTextEpsilon, node.fabricTextEpsilon);
          }
          intsBase[size_t(slot) * peach_scene::kI32Stride + peach_scene::kTag] = node.tag;
          auto& facts = factsBase[slot];
          facts.tag = node.tag;
          facts.coreAnimationLayer = (node.hostFlags & kNodeHostCoreAnimationLayer) != 0;
          facts.swiftLayout = (node.hostFlags & kNodeHostSwiftLayout) != 0;
          entry.values[kZoomScale] = 1.0;
          if (edit.frameBytes) {
            const auto frame = read<peach_rect>(edit.frameBytes);
            double* lanes = doublesBase + size_t(slot) * peach_scene::kF64Stride;
            lanes[peach_scene::kX] = frame.x;
            lanes[peach_scene::kY] = frame.y;
            lanes[peach_scene::kWidth] = frame.width;
            lanes[peach_scene::kHeight] = frame.height;
            ++lanes[peach_scene::kBoundsGen];
            entry.values[kSubtreeFrameEpoch] = frameEpoch;
          }
        }
      } else {
        for (uint32_t nodeIdx : freshNodes_) {
          const auto& edit = packetNodes_[nodeIdx];
          const peach_node node = edit.added;
          handlesData[nodeIdx] = node;
          const int slot = static_cast<int32_t>(node);
          const Payload payload{PEACH_SCENE_NODE, node, kFreshNodeFlags, 0,
                                sizeof(peach_scene_node_record), true};
          applyRecord(&context, slot, payload, edit.nodeBytes);
          if (edit.frameBytes) {
            const auto frame = read<peach_rect>(edit.frameBytes);
            double* lanes = table_.doubles(slot);
            lanes[peach_scene::kX] = frame.x;
            lanes[peach_scene::kY] = frame.y;
            lanes[peach_scene::kWidth] = frame.width;
            lanes[peach_scene::kHeight] = frame.height;
            ++lanes[peach_scene::kBoundsGen];
            table_.slot(slot).record->values[kSubtreeFrameEpoch] = frameEpoch;
          }
        }
      }
      const bool skipCreatedFrame = (fastApplyFlags & kFastSkipCreatedFrame) != 0;
      const bool skipCreatedNode = (fastApplyFlags & kFastSkipCreatedNode) != 0;
      const bool skipHit = (fastApplyFlags & kFastSkipHitApply) != 0;
      const bool directHit = (fastApplyFlags & kFastAdoptHitDirect) != 0;
      std::vector<peach_node> stacking;
      const size_t recCount = records.size();
      const Record* const recData = records.data();
      for (size_t idx = 0; idx < recCount;) {
        if (applyFresh) {
          const size_t consumed = applyFresh(
              user, recData + idx, recCount - idx, handlesData, fastApplyFlags);
          idx += consumed;
          if (idx >= recCount) break;
        }
        const auto& record = recData[idx++];
        const uint16_t type = record.type;
        const peach_node node = handlesData[record.nodeIndex];
        const int slot = static_cast<int32_t>(node);
        switch (type) {
          case PEACH_SCENE_FRAME:
            if (skipCreatedFrame) {
              const auto frame = read<peach_rect>(record.bytes);
              double* lanes = table_.doubles(slot);
              lanes[peach_scene::kX] = frame.x;
              lanes[peach_scene::kY] = frame.y;
              lanes[peach_scene::kWidth] = frame.width;
              lanes[peach_scene::kHeight] = frame.height;
              ++lanes[peach_scene::kBoundsGen];
              if (__builtin_expect(!frameEpoch, 0)) {
                ++table_.clocks[0];
                frameEpoch = table_.clocks[7];
                context.frameEpoch = frameEpoch;
              }
              table_.slot(slot).record->values[kSubtreeFrameEpoch] = frameEpoch;
              break;
            }
            applyRecord(&context, slot,
                Payload{type, node, static_cast<uint32_t>(record.hint), 0, record.length, true},
                record.bytes);
            break;
          case PEACH_SCENE_PAINT_PROPS:
            if (skipCreatedNode && record.hint == kPaintPropsRevisionsOnly) {
              auto& facts = peach_paint::paintNodeFacts[slot];
              uint32_t wireFlags;
              std::memcpy(&wireFlags, record.bytes + 8, sizeof wireFlags);
              wireFlags &= ~peach_paint::kNodePromoted;
              if (wireFlags) facts.flags |= wireFlags;
              std::memcpy(&facts.wireSubtreeRevision, record.bytes + 16 + 6 * sizeof(double), sizeof(double));
              std::memcpy(&facts.styleEpoch, record.bytes + 16 + 7 * sizeof(double), sizeof(double));
              std::memcpy(&facts.contentEpoch, record.bytes + 16 + 8 * sizeof(double), sizeof(double));
              break;
            }
            if (apply) {
              const Payload payload{type, node, static_cast<uint32_t>(record.hint), 0,
                                    record.length, true};
              apply(user, slot, payload, record.bytes);
            }
            break;
          case PEACH_SCENE_LANES:
            if (skipCreatedNode && record.hint == kLanesClipModeOnly) {
              peach_paint::paintNodeFacts[slot].clipMode = static_cast<peach_scene::OverflowClipMode>(
                  record.bytes[offsetof(peach_scene_lanes_record, clipMode)]);
              break;
            }
            if (apply) {
              const Payload payload{type, node, static_cast<uint32_t>(record.hint), 0,
                                    record.length, true};
              apply(user, slot, payload, record.bytes);
            }
            break;
          case PEACH_SCENE_STYLE:
          case PEACH_SCENE_PAINT_STYLE:
          case PEACH_SCENE_TEXT:
          case PEACH_SCENE_IMAGE:
          case PEACH_SCENE_SVG_PICTURE:
            if (apply) {
              const Payload payload{type, node, static_cast<uint32_t>(record.hint), 0,
                                    record.length, true};
              apply(user, slot, payload, record.bytes);
            }
            break;
          case PEACH_SCENE_HIT:
            if (directHit) {
              if (record.length) hit_packet::adopt(slot, record.bytes);
              else table_.slot(slot).record->hit.reset();
              break;
            }
            if (skipHit) break;
            applyRecord(&context, slot,
                Payload{type, node, static_cast<uint32_t>(record.hint), 0, record.length, true},
                record.bytes);
            break;
          case PEACH_SCENE_STACKING: {
            stacking.clear();
            for (size_t at = 0; at < record.length; at += sizeof(peach_node)) {
              const auto remote = read<peach_node>(record.bytes + at);
              const auto member = remote ? local(remote) : PEACH_NODE_NONE;
              if (!at || member) stacking.push_back(member);
            }
            const Payload payload{PEACH_SCENE_STACKING, node, 0, 0,
                                  uint32_t(stacking.size() * sizeof(peach_node)), false};
            applyRecord(&context, slot, payload, reinterpret_cast<const uint8_t*>(stacking.data()));
            break;
          }
          case PEACH_SCENE_CSS_PAINT_PARENT:
            if (record.length) {
              auto projection = read<peach_scene_css_paint_parent_record>(record.bytes);
              projection.host = projection.host ? local(projection.host) : PEACH_NODE_NONE;
              projection.containing = projection.containing ? local(projection.containing) : PEACH_NODE_NONE;
              const Payload payload{PEACH_SCENE_CSS_PAINT_PARENT, node, 0, 0, sizeof projection, false};
              applyRecord(&context, slot, payload, reinterpret_cast<const uint8_t*>(&projection));
            } else {
              applyRecord(&context, slot,
                  Payload{type, node, static_cast<uint32_t>(record.hint), 0, record.length, true},
                  record.bytes);
            }
            break;
          case PEACH_SCENE_CENTERED:
            if (record.length) {
              auto inputs = read<peach_scene_centered_record>(record.bytes);
              inputs.leading = local(inputs.leading);
              inputs.trailing = local(inputs.trailing);
              const Payload payload{PEACH_SCENE_CENTERED, node, 0, 0, sizeof inputs, false};
              applyRecord(&context, slot, payload, reinterpret_cast<const uint8_t*>(&inputs));
            } else {
              applyRecord(&context, slot,
                  Payload{type, node, static_cast<uint32_t>(record.hint), 0, record.length, true},
                  record.bytes);
            }
            break;
          case PEACH_SCENE_LAYER_SHADER:
            if (record.length) {
              auto header = read<peach_scene_layer_shader_record>(record.bytes);
              if (header.contentNode) {
                header.contentNode = local(header.contentNode);
                std::vector<uint8_t> copy(record.bytes, record.bytes + record.length);
                std::memcpy(copy.data(), &header, sizeof header);
                const Payload payload{PEACH_SCENE_LAYER_SHADER, node, 0, 0,
                                      static_cast<uint32_t>(copy.size()), false};
                applyRecord(&context, slot, payload, copy.data());
              } else {
                applyRecord(&context, slot,
                    Payload{type, node, static_cast<uint32_t>(record.hint), 0, record.length, true},
                    record.bytes);
              }
            } else {
              applyRecord(&context, slot,
                  Payload{type, node, static_cast<uint32_t>(record.hint), 0, record.length, true},
                  record.bytes);
            }
            break;
          default:
            applyRecord(&context, slot,
                Payload{type, node, static_cast<uint32_t>(record.hint), 0, record.length, true},
                record.bytes);
            break;
        }
      }
      if (frameEpoch) context.frameEpoch = frameEpoch;
      if (observe) observe(user, Changes{.full = true});
      return PEACH_OK;
    }
    if (observe) {
      Changes changes{.full = !incrementalFull && (full || retire)};
      if (!changes.full) {
        if (incrementalFull) {
          for (const auto& [remote, handle] : previous.nodes.buckets()) {
            if (!handle || !removed(remote)) continue;
            const int slot = table_.resolve(handle);
            if (slot >= 0) changes.before.push_back(slot);
          }
          for (uint32_t i : declarations_) {
            const auto& edit = packetNodes_[records[i].nodeIndex];
            if (edit.added || edit.has(PEACH_SCENE_CHILDREN) || !edit.old) continue;
            const int slot = table_.resolve(edit.old);
            if (slot < 0) continue;
            const auto* stored = table_.record(edit.old);
            if (stored && !stored->children.empty()) {
              changes.before.push_back(slot);
              changes.after.push_back(slot);
            }
          }
        }
        for (auto& record : records) {
          if (record.unchanged || record.positionOnly || record.type == PEACH_SCENE_HIT ||
              record.type == PEACH_SCENE_GUEST_VIEW ||
              record.type == PEACH_SCENE_SHARED_LAYOUT ||
              record.type == PEACH_SCENE_FRAME ||
              record.type == PEACH_SCENE_ONE_TRANSFORM) continue;
          auto& edit = packetNodes_[record.nodeIndex];
          if ((!incrementalFull || edit.restUnchanged) && classifyLayerMotion && edit.old &&
              (record.type == PEACH_SCENE_LANES || record.type == PEACH_SCENE_STYLE ||
               record.type == PEACH_SCENE_SCROLL_POSITION || record.type == PEACH_SCENE_SCROLL ||
               record.type == PEACH_SCENE_SCROLL_PAINT || record.type == PEACH_SCENE_PAINT_PROPS ||
               (record.type == PEACH_SCENE_IMAGE && !incrementalFull && !edit.has(PEACH_SCENE_NODE)))) {
            const int slot = table_.resolve(edit.old);
            if (slot >= 0) {
              const int kind = classifyLayerMotion(user, slot, record.type, record.bytes, record.length);
              if (kind == 2) { record.unchanged = true; continue; }
              if (kind == 1) { record.layerMotionOnly = true; continue; }
              if (kind == kAwaitingPixels) { record.awaitingPixels = true; continue; }
            }
          }
          if (!incrementalFull && record.type == PEACH_SCENE_PAINT_PROPS && edit.old &&
              edit.has(PEACH_SCENE_CHILDREN)) {
            const bool same = peach_paint_record::sameOwnPaintProps(*table_.record(edit.old),
                table_.resolve(edit.old), record.bytes, record.length, true, false,
                stripRemote, record.hint, nonVisualNames);
            record.samePaintProps = same ? 2 : 1;
            if (same) continue;
          }
          edit.hasOtherVisual = true;
        }
        for (const auto& record : records) {
          if (record.unchanged || record.awaitingPixels || record.type == PEACH_SCENE_HIT ||
              record.type == PEACH_SCENE_GUEST_VIEW ||
              record.type == PEACH_SCENE_SHARED_LAYOUT) continue;
          auto& edit = packetNodes_[record.nodeIndex];
          if (record.positionOnly && edit.positionOnlyFrame && !edit.hasOtherVisual &&
              !edit.has(PEACH_SCENE_NODE) && !edit.has(PEACH_SCENE_RELEASE) && edit.old) {
            continue;
          }
          if (((record.type == PEACH_SCENE_FRAME && edit.positionOnlyFrame) ||
               record.type == PEACH_SCENE_ONE_TRANSFORM || record.layerMotionOnly) &&
              edit.old && !edit.hasOtherVisual && (edit.restUnchanged || !edit.has(PEACH_SCENE_NODE)) &&
              !edit.has(PEACH_SCENE_RELEASE) &&
              (edit.restUnchanged || !edit.has(PEACH_SCENE_FRAME) || edit.positionOnlyFrame)) {
            if (!edit.positionMoveRecorded) {
              const int slot = table_.resolve(edit.old);
              if (slot >= 0) {
                edit.positionMoveRecorded = true;
                changes.positionMoves.push_back(slot);
              }
            }
            continue;
          }
          if (!incrementalFull && record.type == PEACH_SCENE_PAINT_PROPS && edit.old) {
            const bool same = record.samePaintProps
                ? record.samePaintProps == 2
                : peach_paint_record::sameOwnPaintProps(*table_.record(edit.old),
                    table_.resolve(edit.old), record.bytes, record.length, true, false,
                    stripRemote, record.hint, nonVisualNames);
            if (same) continue;
          }
          if (record.type == PEACH_SCENE_CHILDREN && edit.old && !hasRetained) {
            const auto start = changes.childEdits.size();
            if (collectChildEdits(table_, edit.old, record, lookupNode, changes.childEdits)) continue;
            changes.childEdits.resize(start);
          }
          if (edit.old) {
            const int slot = table_.resolve(edit.old);
            if (slot >= 0) {
              changes.before.push_back(slot);
              if (record.type == PEACH_SCENE_TEXT) changes.textEdits.push_back(slot);
            }
          }
          if (const auto node = live(active(edit)))
            changes.after.push_back(table_.resolve(node));
        }
      }
      observe(user, std::move(changes));
    }
    if (onReparent) {
      for (const auto& [childSlot, child] : reparented) onReparent(user, childSlot, child);
    }
    const int rootSlot = root ? table_.resolve(root) : -1;
    return txn.commit(rootSlot, applyRecord, &context);
  };
  if (!topologyChanged) {
    if (root != previous.root) return abandon(PEACH_E_STATE);
    const auto status = commit();
    if (status != PEACH_OK) return abandon(status);
    found->second.sequence = batch.sequence;
    if (!found->second.nodeDigests.empty())
      for (const auto& edit : packetNodes_) digestDelta(found->second, edit);
    for (peach_node handle : scrollUpdates) updateScrollIndex(found->second, handle);
    if (importedSceneCommittedObserver) importedSceneCommittedObserver();
    return {PEACH_OK, root, batch.operations};
  }
  if (fresh || retire) {
    for (const auto& [remote, handle] : previous.retained.buckets()) {
      if (!handle || table_.resolve(handle) < 0) continue;
      const auto status = txn.release(handle);
      if (status != PEACH_OK) return abandon(status);
    }
  }
  if (deltaTopology) {
    for (uint32_t i : releases_) {
      const auto& edit = packetNodes_[records[i].nodeIndex];
      if (!edit.old) return abandon(PEACH_E_STALE_HANDLE, i);
      const int slot = table_.resolve(edit.old);
      if (slot < 0) continue;
      if (!keepsRetained(edit.remote)) {
        const auto status = txn.release(edit.old);
        if (status != PEACH_OK) return abandon(status, i);
      }
      if (incrementalTags)
        removedTags.emplace_back(table_.integers(slot)[peach_scene::kTag], edit.old);
    }
  } else {
    for (const auto& [remote, handle] : previous.nodes.buckets()) {
      if (!handle || (!fresh && !retire && (!removed(remote) || keepsRetained(remote))) ||
          table_.resolve(handle) < 0) continue;
      const auto status = txn.release(handle);
      if (status != PEACH_OK) return abandon(status);
    }
    if (full) {
      if (freshTree) {
        for (uint32_t nodeIdx : freshNodes_) {
          if (!packetNodes_[nodeIdx].has(PEACH_SCENE_FRAME))
            return abandon(PEACH_E_SCHEMA);
        }
      } else {
        for (uint32_t i : declarations_) {
          const auto& edit = packetNodes_[records[i].nodeIndex];
          if (!edit.has(PEACH_SCENE_FRAME))
            return abandon(PEACH_E_SCHEMA, i);
        }
      }
    }
  }
  const size_t expectedNodes = deltaTopology
      ? previous.nodes.size() - releases_.size() + addedCount
      : (freshTree ? freshNodes_.size() : declarations_.size());
  const size_t cap = table_.capacity();
  if (fastDelta) {
    if (deltaStamp_.size() < cap) {
      deltaStamp_.resize(cap, 0);
      inDelta_.resize(cap, 0);
    }
    if (parentStamp_.size() < cap) {
      parentStamp_.resize(cap, 0);
      newParent_.resize(cap, -1);
    }
    if (cycleStamp_.size() < cap) cycleStamp_.resize(cap, 0);
    const int rootSlot = table_.resolve(root);
    if (rootSlot < 0) return abandon(PEACH_E_STATE);
    std::vector<int> touched;
    touched.reserve(parents_.size() * 2 + declarations_.size() + releases_.size());
    const auto addDelta = [&](int slot, int delta) {
      if (deltaStamp_[slot] != epoch_) {
        deltaStamp_[slot] = epoch_;
        inDelta_[slot] = 0;
        touched.push_back(slot);
      }
      inDelta_[slot] += delta;
    };
    const auto detachOldChildren = [&](peach_node handle) {
      return visitImportedChildren(handle, [&](peach_node child, peach_node remote) {
        if (removed(remote)) return PEACH_OK;
        const int childSlot = table_.resolve(child);
        if (childSlot < 0) return PEACH_E_STATE;
        addDelta(childSlot, -1);
        return PEACH_OK;
      }) == PEACH_OK;
    };
    for (uint32_t i : parents_) {
      const auto& record = records[i];
      const auto& edit = packetNodes_[record.nodeIndex];
      const peach_node pHandle = active(edit);
      const int pSlot = table_.resolve(pHandle);
      if (pSlot < 0) return abandon(PEACH_E_STATE);
      if (!edit.added && !detachOldChildren(pHandle)) return abandon(PEACH_E_STATE);
      for (size_t at = 0; at < record.length; at += sizeof(peach_node)) {
        const auto childHandle = lookupNode(read<peach_node>(record.bytes + at));
        const int childSlot = childHandle ? table_.resolve(childHandle) : -1;
        if (childSlot < 0) return abandon(PEACH_E_STATE);
        addDelta(childSlot, +1);
        parentStamp_[childSlot] = epoch_;
        newParent_[childSlot] = pSlot;
      }
    }
    for (uint32_t i : releases_) {
      const peach_node rHandle = packetNodes_[records[i].nodeIndex].old;
      if (rHandle && table_.resolve(rHandle) >= 0 && !detachOldChildren(rHandle))
        return abandon(PEACH_E_STATE);
    }
    // every surviving node keeps in-degree 1, root keeps 0, and every created node gains 1.
    for (uint32_t i : declarations_) {
      const auto& edit = packetNodes_[records[i].nodeIndex];
      if (!edit.added) continue;
      const int cSlot = table_.resolve(edit.added);
      if (cSlot < 0 || deltaStamp_[cSlot] != epoch_ || inDelta_[cSlot] != 1)
        return abandon(PEACH_E_STATE);
      inDelta_[cSlot] = 0;
    }
    for (const int slot : touched) {
      if (inDelta_[slot] != 0) return abandon(PEACH_E_STATE);
    }
    // with root in-degree 0 and every other node in-degree 1, a cycle must pass through an edited parent.
    constexpr uint32_t kMaxCycleEpoch = ~uint32_t{0};
    if (cycleEpoch_ > kMaxCycleEpoch - static_cast<uint32_t>(parents_.size()) - 4u) {
      std::fill(cycleStamp_.begin(), cycleStamp_.end(), 0);
      cycleEpoch_ = 0;
    }
    const uint32_t safeEpoch = ++cycleEpoch_;
    cycleStamp_[rootSlot] = safeEpoch;
    std::vector<int> chain;
    for (uint32_t i : parents_) {
      int at = table_.resolve(active(packetNodes_[records[i].nodeIndex]));
      if (at < 0 || cycleStamp_[at] == safeEpoch) continue;
      const uint32_t visitEpoch = ++cycleEpoch_;
      chain.clear();
      while (at >= 0 && cycleStamp_[at] != safeEpoch) {
        if (cycleStamp_[at] == visitEpoch) return abandon(PEACH_E_STATE);
        cycleStamp_[at] = visitEpoch;
        chain.push_back(at);
        if (parentStamp_[at] == epoch_) at = newParent_[at];
        else at = table_.integers(at)[peach_scene::kParent];
      }
      if (at < 0) return abandon(PEACH_E_STATE);
      for (const int s : chain) cycleStamp_[s] = safeEpoch;
    }
  } else if (!freshTree) {
  if (seenStamp_.size() < cap) seenStamp_.resize(cap, 0);
  if (overrideStamp_.size() < cap) {
    overrideStamp_.resize(cap, 0);
    overrideSpan_.resize(cap, {0, 0});
  }
  const bool hasReleased = !releases_.empty();
  size_t seenCount = 0;
  auto& pending = dfsPending_;
  pending.clear();
  if (root) {
    const int rootSlot = table_.resolve(root);
    if (rootSlot < 0) return abandon(PEACH_E_STATE);
    pending.push_back(rootSlot);
  }
  while (!pending.empty()) {
    const int slot = pending.back();
    pending.pop_back();
    if (slot < 0) return abandon(PEACH_E_STATE);
    if (seenStamp_[slot] == epoch_) return abandon(PEACH_E_STATE);
    seenStamp_[slot] = epoch_;
    ++seenCount;
    if (overrideStamp_[slot] == epoch_) {
      const auto [start, count] = overrideSpan_[slot];
      for (uint32_t k = 0; k < count; ++k) pending.push_back(resolvedChildren_[start + k]);
    } else if (!fresh) {
      const auto status = visitImportedChildren(table_.handle(slot), [&](peach_node child, peach_node remote) {
        if ((hasReleased || full) && removed(remote)) return PEACH_OK;
        if (oldRetained && oldRetained->get(remote)) child = lookupNode(remote);
        if (child) {
          const int childSlot = table_.resolve(child);
          if (childSlot < 0) return PEACH_E_STATE;
          pending.push_back(childSlot);
        }
        return PEACH_OK;
      });
      if (status != PEACH_OK) return abandon(status);
    }
  }
  if (seenCount != expectedNodes) return abandon(PEACH_E_STATE);
  }
  struct BulkRetireScope {
    bool& flag;
    bool prev;
    BulkRetireScope(bool& f, bool enable) : flag(f), prev(f) { if (enable) flag = true; }
    ~BulkRetireScope() { flag = prev; }
  };
  peach_status status;
  {
    BulkRetireScope bulk(bulkRetiring_, fresh || retire);
    status = commit();
  }
  if (status != PEACH_OK) return abandon(status);
  auto& owner = found == owners_.end() ? owners_[key] : found->second;
  owner.generation = batch.owner.generation;
  owner.sequence = batch.sequence;
  owner.root = root;
  owner.retired = retire;
  if (fresh || retire) {
    if (!owner.scrolls.empty()) peach::scroll::importedSlotBasesChanged = true;
    owner.nodes = {};
    owner.retained = {};
    owner.scrolls = {};
    owner.nodeDigests.clear();
    owner.tags = {};
    owner.tagsDirty = false;
  }
  if (trackFullDigests) {
    owner.nodeDigests.clear();
    owner.nodeDigests.reserve(packetNodes_.size());
    for (const auto& edit : packetNodes_) {
      if (edit.has(PEACH_SCENE_NODE)) owner.nodeDigests.emplace(edit.remote, edit.digest);
    }
  } else if (digestNewNodes || !owner.nodeDigests.empty()) {
    // scroll offsets, input props and resolved paint references have receiver-side state.
    constexpr uint64_t receiverState = (uint64_t{1} << PEACH_SCENE_SCROLL) |
        (uint64_t{1} << PEACH_SCENE_SCROLL_POSITION) | (uint64_t{1} << PEACH_SCENE_GUEST_VIEW) |
        (uint64_t{1} << PEACH_SCENE_CSS_PAINT_PARENT);
    for (const auto& edit : packetNodes_) {
      if (digestNewNodes && edit.added && edit.kind != PEACH_NODE_SCROLL &&
          !(edit.digest.records & receiverState)) {
        owner.nodeDigests.emplace(edit.remote, edit.digest);
      } else {
        digestDelta(owner, edit);
      }
    }
  }
  if (!newRetained_.empty()) {
    owner.retained.reserve(owner.retained.size() + newRetained_.size());
    for (const auto& [remote, handle] : newRetained_.buckets())
      if (handle) owner.retained.set(remote, handle);
  }
  if (deltaTopology) {
    for (uint32_t i : releases_) owner.nodes.erase(packetNodes_[records[i].nodeIndex].remote);
  } else {
    owner.nodes.clear();
  }
  owner.nodes.reserve(expectedNodes);
  if (incrementalTags) {
    for (const auto& [oldTag, handle] : removedTags) {
      if (owner.tags.get(oldTag) == handle) owner.tags.erase(oldTag);
    }
  }
  if (freshTree && freshNodes_.size() == packetNodes_.size()) {
    for (const auto& edit : packetNodes_) owner.nodes.insertUnique(edit.remote, edit.added);
  } else if (freshTree) {
    for (uint32_t nodeIdx : freshNodes_) {
      const auto& edit = packetNodes_[nodeIdx];
      owner.nodes.set(edit.remote, edit.added);
    }
  } else {
    for (uint32_t i : declarations_) {
      const auto& edit = packetNodes_[records[i].nodeIndex];
      if (!deltaTopology || edit.added) owner.nodes.set(edit.remote, active(edit));
      if (!incrementalTags || !edit.added) continue;
      const int slot = table_.resolve(edit.added);
      if (slot >= 0) owner.tags.set(table_.integers(slot)[peach_scene::kTag], edit.added);
    }
  }
  if (incrementalTags) {
    for (peach_node handle : retaggedNodes) {
      const int slot = table_.resolve(handle);
      if (slot >= 0) owner.tags.set(table_.integers(slot)[peach_scene::kTag], handle);
    }
    for (peach_node handle : scrollUpdates) updateScrollIndex(owner, handle);
  } else {
    if (!retire) {
      owner.tags.clear();
      owner.tagsDirty = true;
    }
    if (fresh) {
      for (peach_node handle : scrollUpdates) updateScrollIndex(owner, handle);
    } else if (!retire) {
      indexScrolls(owner);
    }
  }
  if (importedSceneCommittedObserver) importedSceneCommittedObserver();
  Result result{PEACH_OK, root, batch.operations, kPacket, std::move(exiting)};
  result.topologyChanged = true;
  return result;
}

peach_status SceneImports::forget(const peach_scene_owner& scope) {
  if (!scope.publisher || (scope.surface == 0) != (scope.generation == 0))
    return PEACH_E_INVALID;
  const auto first = owners_.lower_bound({scope.publisher, scope.surface});
  const auto last = owners_.upper_bound({scope.publisher, scope.surface ? scope.surface : UINT32_MAX});
  if (first == last || (scope.surface && first->second.generation != scope.generation))
    return PEACH_OK;
  size_t releaseCount = 0;
  for (auto owner = first; owner != last; ++owner)
    releaseCount += owner->second.nodes.size() + owner->second.retained.size();
  std::vector<int32_t> retireSlots;
  retireSlots.reserve(releaseCount);
  bool hadScrollSlots = false;
  for (auto owner = first; owner != last; ++owner) {
    if (!owner->second.scrolls.empty()) hadScrollSlots = true;
    for (const auto* group : {&owner->second.nodes, &owner->second.retained}) {
      for (const auto& [remote, handle] : group->buckets()) {
        if (!handle) continue;
        const int slot = table_.resolve(handle);
        if (slot >= 0) retireSlots.push_back(slot);
      }
    }
  }
  const bool prevBulk = bulkRetiring_;
  bulkRetiring_ = true;
  const auto status = table_.retireBulk(std::move(retireSlots), kSceneSurface, &hadScrollSlots);
  bulkRetiring_ = prevBulk;
  if (status != PEACH_OK) return status;
  if (hadScrollSlots) peach::scroll::importedSlotBasesChanged = true;
  owners_.erase(first, last);
  return PEACH_OK;
}

peach_node SceneImports::mountRetained(const peach_scene_owner& scope, int32_t tag,
                                      const peach_rect& frame) {
  const auto found = owners_.find({scope.publisher, scope.surface});
  if (found == owners_.end() || found->second.generation != scope.generation ||
      found->second.retired || tag < 0)
    return PEACH_NODE_NONE;
  ensureTags(found->second);
  if (found->second.tags.get(tag)) return PEACH_NODE_NONE;
  auto& owner = found->second;
  const int root = table_.resolve(owner.root);
  if (root < 0 || !std::isfinite(frame.x) || !std::isfinite(frame.y) ||
      !std::isfinite(frame.width) || !std::isfinite(frame.height) ||
      frame.width < 0 || frame.height < 0) return PEACH_NODE_NONE;
  Txn txn(table_, kSceneSurface);
  peach_node node;
  if (txn.create(PEACH_NODE_BOX, &node) != PEACH_OK) return PEACH_NODE_NONE;
  // sender handles always have a nonzero generation.
  const peach_node localIdentity = uint32_t(table_.resolve(node));
  table_.record(node)->origin.emplace(peach_scene_identity{scope, localIdentity});
  const peach_scene_node_record record{PEACH_NODE_BOX, tag, 0, 0, 0};
  ApplyContext context{table_, nullptr, nullptr};
  if (txn.insert(owner.root, node, PEACH_NODE_NONE) != PEACH_OK ||
      txn.payload(PEACH_SCENE_NODE, node, 0, &record, sizeof record) != PEACH_OK ||
      txn.payload(PEACH_SCENE_FRAME, node, 0, &frame, sizeof frame) != PEACH_OK ||
      txn.commit(root, applyRecord, &context) != PEACH_OK) {
    txn.abandon();
    return PEACH_NODE_NONE;
  }
  owner.retained.set(localIdentity, node);
  owner.tags.set(tag, node);
  return node;
}

peach_status SceneImports::releaseExit(const peach_scene_owner& scope, int32_t tag,
                                       std::vector<int32_t>& released) {
  released.clear();
  const auto owner = owners_.find({scope.publisher, scope.surface});
  if (owner == owners_.end() || owner->second.generation != scope.generation) return PEACH_OK;
  ensureTags(owner->second);
  const auto root = owner->second.tags.get(tag);
  if (!root) return PEACH_OK;
  std::vector<peach_node> pending{root};
  Txn txn(table_, kSceneSurface);
  while (!pending.empty()) {
    const auto handle = pending.back();
    pending.pop_back();
    const auto* node = table_.record(handle);
    if (!node || !node->origin || !owner->second.retained.get(node->origin->node))
      continue;
    const auto status = txn.release(handle);
    if (status != PEACH_OK) {
      txn.abandon();
      released.clear();
      return status;
    }
    released.push_back(node->tag);
    pending.insert(pending.end(), node->children.begin(), node->children.end());
  }
  const bool prevBulk = bulkRetiring_;
  bulkRetiring_ = true;
  const auto status = txn.commit(-1, nullptr, nullptr);
  bulkRetiring_ = prevBulk;
  if (status != PEACH_OK) {
    txn.abandon();
    released.clear();
  }
  return status;
}

void SceneImports::snapshot(SnapshotWriter& out) const {
  out.value(static_cast<uint32_t>(owners_.size()));
  for (const auto& [key, owner] : owners_) {
    out.value(key.first); out.value(key.second);
    out.value(owner.generation); out.value(owner.sequence); out.value(owner.retired);
    out.value(owner.root);
    for (const auto* group : {&owner.nodes, &owner.retained}) {
      std::vector<NodeHandles::Entry> entries;
      entries.reserve(group->size());
      for (const auto& entry : group->buckets())
        if (entry.second) entries.push_back(entry);
      std::sort(entries.begin(), entries.end());
      out.value(static_cast<uint32_t>(entries.size()));
      for (const auto& [remote, local] : entries) { out.value(remote); out.value(local); }
    }
  }
}

void SceneImports::restore(SnapshotReader& in) {
  owners_.clear();
  const auto count = in.value<uint32_t>();
  for (uint32_t index = 0; index < count; ++index) {
    const auto publisher = in.value<uint64_t>();
    const auto surface = in.value<uint32_t>();
    auto& owner = owners_[{publisher, surface}];
    owner.generation = in.value<uint32_t>(); owner.sequence = in.value<uint64_t>();
    owner.retired = in.value<bool>(); owner.root = in.value<peach_node>();
    for (auto* group : {&owner.nodes, &owner.retained}) {
      const auto nodes = in.value<uint32_t>();
      group->reserve(nodes);
      for (uint32_t node = 0; node < nodes; ++node) {
        const auto remote = in.value<peach_node>();
        const auto local = in.value<peach_node>();
        if (local && !group->get(remote)) group->set(remote, local);
      }
    }
    owner.tagsDirty = true;
    indexScrolls(owner);
  }
}

}  // namespace peach_core_scene
