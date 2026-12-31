#include "accessibility_record.h"

#include <cmath>
#include <iterator>

namespace peach::accessibility::wire {

std::vector<uint8_t> accessibilityRecord(uint32_t flags, uint32_t role,
    std::string_view label, std::string_view hint, std::string_view identifier, std::string_view value,
    bool container, std::span<const std::string_view> inputLabels, std::string_view semanticRole) {
  const std::string_view strings[] = {label, hint, value, identifier};
  const bool hasInputLabels = !inputLabels.empty();
  const bool semantic = !semanticRole.empty();
  const uint32_t headerFlags =
      flags | (hasInputLabels || semantic ? kExtended : 0u) | (semantic ? kSemantic : 0u);
  const uint32_t headerContainer = uint32_t(container) | (hasInputLabels ? kInputLabels : 0u);
  const size_t headerWords = 12 + (hasInputLabels ? kExtensionBytes / 4 + inputLabels.size() * 2
                                  : semantic ? kSemanticBytes / 4 : 0);
  std::vector<uint32_t> words(headerWords, 0);
  words[0] = headerFlags;
  words[1] = role;
  words[2] = headerContainer;
  words[3] = 0;
  uint32_t size = uint32_t(headerWords * sizeof(uint32_t));
  for (size_t index = 0; index < std::size(strings); ++index) {
    words[4 + index * 2] = size;
    words[5 + index * 2] = uint32_t(strings[index].size());
    size += uint32_t(strings[index].size());
  }
  if (semantic) {
    for (const size_t index : {0, 2, 4, 20, 28}) words[12 + index] = size;
    words[12 + 21] = uint32_t(semanticRole.size());
    size += uint32_t(semanticRole.size());
  }
  if (hasInputLabels) {
    for (size_t index = 0; index < 3; ++index) words[12 + index * 2] = size;
    words[12 + 19] = uint32_t(inputLabels.size());
    size_t slot = 12 + kExtensionBytes / 4;
    for (const auto item : inputLabels) {
      words[slot] = size;
      words[slot + 1] = uint32_t(item.size());
      size += uint32_t(item.size());
      slot += 2;
    }
  }
  std::vector<uint8_t> bytes(headerWords * sizeof(uint32_t));
  std::memcpy(bytes.data(), words.data(), bytes.size());
  bytes.reserve(size);
  for (const auto string : strings)
    bytes.insert(bytes.end(), string.begin(), string.end());
  bytes.insert(bytes.end(), semanticRole.begin(), semanticRole.end());
  for (const auto item : inputLabels)
    bytes.insert(bytes.end(), item.begin(), item.end());
  return bytes;
}
namespace {
// the states word: pressed, current, popup, orientation, required, invalid
constexpr struct {
  uint32_t shift, mask, max;
} kStates[] = {{0, 3, 3}, {2, 7, 7}, {5, 7, 6}, {8, 3, 2}, {10, 1, 1}, {11, 1, 1}};
}  // namespace

bool validUtf8(const uint8_t* bytes, size_t len) {
  for (size_t i = 0; i < len;) {
    const uint8_t lead = bytes[i];
    if (lead < 0x80) {
      ++i;
      continue;
    }
    const size_t size = (lead >> 5) == 6 ? 2 : (lead >> 4) == 14 ? 3 : (lead >> 3) == 30 ? 4 : 0;
    if (!size || i + size > len) return false;
    uint32_t cp = lead & (0x7fu >> size);
    for (size_t k = 1; k < size; ++k) {
      if ((bytes[i + k] & 0xc0) != 0x80) return false;
      cp = (cp << 6) | (bytes[i + k] & 0x3f);
    }
    if ((size == 2 && cp < 0x80) || (size == 3 && (cp < 0x800 || (cp >= 0xd800 && cp <= 0xdfff))) ||
        (size == 4 && (cp < 0x10000 || cp > 0x10ffff)))
      return false;
    i += size;
  }
  return true;
}

peach_status validate(const uint8_t* bytes, size_t len) {
  if (!bytes || len < 48) return PEACH_E_INVALID;
  const uint32_t count = word(bytes, 3);
  const uint32_t flags = word(bytes, 0);
  if ((flags & ~(kExtended | kSemantic | kPropsFlags)) ||
      word(bytes, 1) > PEACH_ACCESSIBILITY_ROLE_PROGRESS_BAR ||
      (word(bytes, 2) & ~(7u | (((flags & kExtended) && !(flags & kSemantic)) ? kInputLabels : 0u))) ||
      count > (len - 48) / 16)
    return PEACH_E_INVALID;
  const size_t base = 48 + size_t(count) * 16;
  const bool extended = (flags & kExtended) != 0;
  const bool semantic = (flags & kSemantic) != 0;
  const size_t extensionBytes = semantic ? kSemanticBytes : kExtensionBytes;
  if ((semantic && !extended) || (extended && len - base < extensionBytes)) return PEACH_E_INVALID;
  size_t ids = 0;
  if (extended) {
    const size_t room = (len - base - extensionBytes) / 8;
    constexpr size_t kIdCounts[] = {7, 16, 17, 18, 24, 25, 26};
    for (const size_t at : kIdCounts) {
      if (!semantic && at >= 24) break;
      const uint32_t n = word(bytes, base / 4 + at);
      if (n > room - ids) return PEACH_E_INVALID;
      ids += n;
    }
    const uint32_t states = word(bytes, base / 4 + 14);
    uint32_t known = 0;
    for (const auto& state : kStates) {
      if (((states >> state.shift) & state.mask) > state.max) return PEACH_E_INVALID;
      known |= state.mask << state.shift;
    }
    const uint32_t booleans = word(bytes, base / 4 + 19);
    const bool hasInputLabels = !semantic && (word(bytes, 2) & kInputLabels);
    if (states & ~known) return PEACH_E_INVALID;
    if (hasInputLabels) {
      if (booleans > room - ids) return PEACH_E_INVALID;
      ids += booleans;
    } else if (!semantic && booleans) {
      return PEACH_E_INVALID;
    }
    if (semantic && ((booleans >> kHtmlLabelShift) > PEACH_ACCESSIBILITY_HTML_LABELABLE ||
                     (booleans & (booleans >> 1) & 0x5555u) ||
                     static_cast<int32_t>(word(bytes, base / 4 + 22)) < -1 ||
                     static_cast<int32_t>(word(bytes, base / 4 + 30)) < -1 ||
                     static_cast<int32_t>(word(bytes, base / 4 + 31)) < -1 ||
                     word(bytes, base / 4 + 27) > 7))
      return PEACH_E_INVALID;
  }
  const size_t header = base + (extended ? extensionBytes + ids * 8 : 0);
  const auto validString = [&](size_t at) {
    const size_t start = word(bytes, at), length = word(bytes, at + 1);
    return start >= header && start <= len && length <= len - start &&
           validUtf8(bytes + start, length);
  };
  for (size_t at = 4; at < base / 4 + (extended ? 6 : 0); at += 2) {
    if (!validString(at)) return PEACH_E_INVALID;
  }
  if (semantic && (!validString(base / 4 + 20) || !validString(base / 4 + 28)))
    return PEACH_E_INVALID;
  for (size_t at = (base + extensionBytes) / 4; extended && at < header / 4; at += 2) {
    if (!validString(at)) return PEACH_E_INVALID;
  }
  if (extended) {
    const uint32_t hasRange = word(bytes, base / 4 + 6);
    if (hasRange > 1) return PEACH_E_INVALID;
    if (hasRange) {
      for (size_t offset = base + 32; offset < base + 56; offset += 8)
        if (!std::isfinite(rangeValue(bytes + offset))) return PEACH_E_INVALID;
    }
  }
  return PEACH_OK;
}

void decodeRecord(const uint8_t* bytes, size_t len, peach_accessibility_record* out) {
  if (!bytes || !len || !out) return;
  const uint32_t flags = word(bytes, 0);
  out->flags = flags & kPropsFlags;
  out->role = word(bytes, 1);
  out->container = word(bytes, 2);
  out->action_count = word(bytes, 3);
  out->label = string(bytes, 4);
  out->hint = string(bytes, 6);
  out->value = string(bytes, 8);
  out->identifier = string(bytes, 10);
  if (flags & kExtended) {
    const size_t at = 12 + size_t(out->action_count) * 4;
    out->language = string(bytes, at);
    out->large_content_title = string(bytes, at + 2);
    out->native_id = string(bytes, at + 4);
    out->has_range = word(bytes, at + 6);
    out->order_count = word(bytes, at + 7);
    if (out->has_range)
      for (size_t index = 0; index < 3; ++index)
        out->range[index] = rangeValue(bytes + (at + 8 + index * 2) * 4);
    const uint32_t states = word(bytes, at + 14);
    uint32_t* const fields[] = {&out->pressed, &out->current, &out->has_popup, &out->orientation,
                                &out->required, &out->invalid};
    for (size_t index = 0; index < std::size(fields); ++index)
      *fields[index] = (states >> kStates[index].shift) & kStates[index].mask;
    out->level = word(bytes, at + 15);
    const bool semantic = (flags & kSemantic) != 0;
    for (size_t relation = 0; relation < (semantic ? PEACH_ACCESSIBILITY_RELATIONS : 3); ++relation)
      out->relation_count[relation] = word(bytes, at + kRelationCounts[relation]);
    if (semantic) {
      const uint32_t booleans = word(bytes, at + 19);
      uint32_t* const tri[] = {&out->disabled_state, &out->selected_state, &out->required_state,
                               &out->invalid_state, &out->read_only_state, &out->multiselectable_state,
                               &out->atomic_state, &out->busy_state};
      for (size_t index = 0; index < std::size(tri); ++index)
        *tri[index] = (booleans >> (index * 2)) & 3u;
      out->live_off = (booleans & kLiveOff) != 0;
      out->html_label = booleans >> kHtmlLabelShift;
      out->semantic_role = string(bytes, at + 20);
      const int32_t setSize = static_cast<int32_t>(word(bytes, at + 22));
      const uint32_t position = word(bytes, at + 23);
      if (setSize) out->set_size = setSize;
      if (position) out->position_in_set = position;
      out->relevant = word(bytes, at + 27);
      out->row_count = static_cast<int32_t>(word(bytes, at + 30));
      out->column_count = static_cast<int32_t>(word(bytes, at + 31));
      out->row_index = word(bytes, at + 32);
      out->column_index = word(bytes, at + 33);
    }
  }
}

peach_status readAction(const uint8_t* bytes, size_t len, uint32_t action,
                        peach_accessibility_action* out) {
  if (!bytes || !len || !out || action >= word(bytes, 3)) return PEACH_E_INVALID;
  *out = {string(bytes, 12 + size_t(action) * 4), string(bytes, 14 + size_t(action) * 4)};
  return PEACH_OK;
}

bool canPerform(const peach_accessibility_record& record, uint32_t action) {
  switch (action) {
    case PEACH_ACCESSIBILITY_ACTION_ACTIVATE:
      return (record.flags & PEACH_ACCESSIBILITY_ACTIVATE) != 0 &&
             !(record.flags & PEACH_ACCESSIBILITY_DISABLED);
    case PEACH_ACCESSIBILITY_ACTION_ESCAPE:
      return (record.flags & PEACH_ACCESSIBILITY_ESCAPE) != 0;
    case PEACH_ACCESSIBILITY_ACTION_MAGIC_TAP:
      return (record.flags & PEACH_ACCESSIBILITY_MAGIC_TAP) != 0;
    case PEACH_ACCESSIBILITY_ACTION_INCREMENT:
    case PEACH_ACCESSIBILITY_ACTION_DECREMENT:
      return (record.flags & PEACH_ACCESSIBILITY_ADJUST) != 0 &&
             !(record.flags & PEACH_ACCESSIBILITY_DISABLED);
    default:
      return action < record.action_count;
  }
}

}  // namespace peach::accessibility::wire
