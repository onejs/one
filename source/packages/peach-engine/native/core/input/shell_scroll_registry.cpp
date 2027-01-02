#include "shell_scroll_registry.h"

#include "hit_test.h"
#include "scroll_drag.h"
#include "scroll_policy.h"
#include "scroll_scene.h"
#include "shell_scroll_entry.h"
#include "../scene_slots.h"
#include "../../composite/mirror_surfaces.h"

#include <cmath>
#include <string>

extern "C" const double* peach_scene_absolute_position(int slot, int self, int ignorePresentation);
extern "C" const double* peach_node_geometry_run(
    double, peach_node, int, int, int, int, double, double, double, double);

namespace peach::scroll {

double imported_scroll_rows(std::string_view surface, std::vector<double>& rows, bool preview) {
  using namespace peach_core_scene;
  auto& table = sceneSlots();
  const auto& surfaces = peach_composite::mirrorSurfaces();
  const auto found = surfaces.find(surface);
  const auto* owner = found == surfaces.end() ? nullptr
      : std::get_if<peach_composite::MirrorPacketOwner>(&found->second);
  const auto state = owner ? table.imports().ownerState(owner->publisher, owner->surface) : std::nullopt;
  if (!state) return 0;
  constexpr size_t slots = MirrorRecords::kSlotCount;
  static_assert(ShellEntry::kRecordSize == 40);
  for (const auto node : table.imports().scrollElements({owner->publisher, owner->surface, state->generation})) {
    const auto* rec = table.record(node);
    if (!rec || rec->scrollConfig.size() < kScrollConfigWords) continue;
    const int slot = table.resolve(node);
    if (slot < 0) continue;
    // canvas tiles share a compositor, but each preview has its own private slot space.
    const double base = preview ? double(slot + 1) * slots : rec->read(kScrollSlotBase);
    if (base <= 0) continue;
    const double* b = rec->scrollConfig.data();
    // the tenant owns pull progress and fires onRefresh during the drag, even with mirrored offsets.
    if (!preview && b[kScrollRefreshDecoration]) continue;
    const double* pos = peach_scene_absolute_position(slot, 1, 0);
    const double* frame = table.doubles(slot);
    const auto extent = table.scrollContentExtent(node);
    const peach_node parent = scroll_ancestor(rec->parent, false);
    const auto* parentRecord = parent ? table.record(parent) : nullptr;
    const bool horizontal = b[0] == 1;
    const double width = frame[peach_scene::kWidth], height = frame[peach_scene::kHeight];
    const bool hitTestable = peach_node_geometry_run(0, node, 12, 0, 0, 0, 0, 0, 0, 0)[0] != 0;
    const auto& hit = peach::hit::get(slot);
    const bool enabled = (preview ? !(uint32_t(b[kScrollRecordOptions]) & PEACH_SCROLL_DISABLED) : !b[5]) &&
        hitTestable && !(hit.press & peach::hit::kPressScrollDisabled);
    const auto sheet = preview && !horizontal
        ? hit.gesture & (peach::hit::kGestureSheetContent | peach::hit::kGestureSheetExpands) : 0;
    const double minZoom = b[24] > 0 ? b[24] : 1, maxZoom = b[25] > 0 ? b[25] : 1;
    const bool bounces = bounces_along_axis(horizontal, b[6] != 0, std::isnan(b[7]) ? -1 : int(b[7] != 0),
        horizontal ? extent[0] : extent[1], horizontal ? width : height);
    const int flags = (horizontal ? 1 : 0) | (b[1] ? 2 : 0) | (b[8] ? 4 : 0) | (b[9] ? 8 : 0) |
        (enabled ? 16 : 0) | (b[2] ? 64 : 0) | (b[47] ? 128 : 0) | (b[48] ? 256 : 0) |
        (b[49] ? 512 : 0) | (b[50] ? 1024 : 0) | (b[15] ? 2048 : 0) | (b[16] ? 4096 : 0) |
        (b[17] ? 8192 : 0) | (b[20] ? 16384 : 0) | (bounces ? 32768 : 0) |
        (b[12] && maxZoom > minZoom ? 0 : 131072) | 262144 | sheet;
    const int snaps = int(b[kScrollSnapCount]);
    const std::string id = std::to_string(int(base));
    const auto shift = [&](int column) {
      const double value = rec->read(column);
      return std::isfinite(value) ? value : 0;
    };
    rows.insert(rows.end(), {double(5 + slots + id.size() + ShellEntry::kRecordSize + std::max(snaps, 0)),
        double(rec->tag), shift(kTreeContentShiftX), shift(kTreeContentShiftY), double(id.size())});
    for (size_t i = 0; i < slots; ++i) rows.push_back(base + double(i));
    rows.insert(rows.end(), id.begin(), id.end());
    rows.insert(rows.end(), {
        0, double(state->generation), double(rec->tag), 0,
        parentRecord ? double(parentRecord->tag) : -1, double(flags),
        pos[0], pos[1], width, height, extent[0], extent[1],
        b[34], b[35], b[36], b[37], b[38], b[39], b[40], b[41],
        rec->values[kZoomScaleSet] ? rec->values[kZoomScale] : (b[26] > 0 ? b[26] : 1), minZoom, maxZoom,
        b[45], b[46], b[51] ? b[52] : NAN, b[51] ? b[53] : NAN, b[42], b[43], b[44], b[29], b[23],
        base, base + 1, base + 3, base + 6, 0, snaps > 0 ? double(snaps) : -1,
        b[kScrollRefreshBaseTopInset], b[kScrollRefreshProgressViewOffset]});
    if (snaps > 0) rows.insert(rows.end(), b + kScrollConfigWords, b + kScrollConfigWords + snaps);
  }
  return state->generation;
}

}  // namespace peach::scroll
