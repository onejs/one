// the placement rules a frame takes from its ancestors' frames once yoga has
// laid it out: uikit control content, swiftui list cells and separators,
// platform views and snapped frames. each reads the authored parent chain
// from the node table and the frames the running readback gave those parents.

#include "layout.h"
#include "../core/style/layout_style.h"
#include <emscripten/emscripten.h>
#include "../core/node_kinds.h"
#include "../core/txn.h"

#include <cmath>
#include <cstdint>
#include <string_view>

namespace {

// the bits a node is bound with (yoga-layout.ts syncStyleRecord)
constexpr int kControlContent = 2;
constexpr int kListCell = 4;
constexpr int kListSeparator = 8;
constexpr int kPlatformView = 16;
constexpr int kSnapped = 32;

double gScale = 1;

const peach_core_scene::NodeRecord* recordAt(int32_t slot) {
  auto* table = peach_core_txn::sceneNodeTable();
  if (!table || slot < 0 || static_cast<size_t>(slot) >= table->capacity()) return nullptr;
  return table->record(table->handle(slot));
}

int32_t parentOf(int32_t slot) {
  const auto* record = recordAt(slot);
  return record ? peach_core_txn::sceneNodeTable()->resolve(record->parent) : -1;
}

bool kindIs(int32_t slot, std::string_view name) {
  const auto* record = recordAt(slot);
  return record && peach_core_scene::kNodeKindNames[static_cast<int>(
      record->values[peach_core_scene::kNodeKind])] == name;
}

double grid(double value) { return peach_layout::roundToGrid(value, gScale); }

double restorePoint(double value, double halfPixel) {
  const double point = std::round(value / halfPixel) * halfPixel;
  return static_cast<float>(point) == value ? point : value;
}

bool listCellOffset(int32_t slot, double halfPixel, double& raw, double& precise) {
  if (slot < 0 || kindIs(slot, "portal-view")) return false;
  if (peach_style_store::layoutFrameRules(slot) & kListCell) return true;
  if (!listCellOffset(parentOf(slot), halfPixel, raw, precise)) return false;
  const double top = peach_layout::frameOf(slot)[1];
  raw += top;
  precise += restorePoint(top, halfPixel);
  return true;
}

// the frame's origin in the coordinates of its portal, or of its root
void hostingOrigin(int32_t slot, const double* frame, double& x, double& y) {
  x = frame[0];
  y = frame[1];
  for (int32_t parent = parentOf(slot); parent >= 0; parent = parentOf(parent)) {
    const double* at = peach_layout::frameOf(parent);
    x += at[0];
    y += at[1];
    if (kindIs(parent, "portal-view")) break;
  }
}

void placeFrame(int32_t slot, int rules, double* frame) {
  if (rules & kControlContent) {
    frame[0] = std::floor(frame[0] * gScale + 1.0 / 1024) / gScale;
    frame[1] = std::floor(frame[1] * gScale + 1.0 / 1024) / gScale;
  }
  if (rules & kListCell) {
    int32_t parent = parentOf(slot);
    double laidOrigin = 0;
    // cells round from the section's unrounded origin, not its grid frame
    double origin = 0;
    while (parent >= 0 && !kindIs(parent, "scrollview") && !kindIs(parent, "portal-view")) {
      const double top = peach_layout::frameOf(parent)[1];
      const double* memo = peach_layout::frameMemo(parent);
      laidOrigin += top;
      origin += memo && !std::isnan(memo[0]) ? memo[0] : top;
      parent = parentOf(parent);
    }
    if (parent >= 0 && kindIs(parent, "scrollview")) {
      origin = peach_layout::snapHalfPixel(origin, gScale);
      const double top = grid(origin + grid(frame[1]));
      // a cell keeps its size from its aligned top, so cells overlap or gap by
      // a pixel, and the separator and the card's mask follow the aligned cells
      const double next = grid(origin + grid(frame[1] + frame[3]));
      if (double* memo = peach_layout::frameMemo(slot)) memo[1] = next - top;
      frame[1] = top - laidOrigin;
      const int32_t card = parentOf(slot);
      if (card >= 0) {
        const double* held = peach_layout::frameOf(card);
        if (frame[1] + frame[3] > held[3]) {
          const double grown[4] = {held[0], held[1], held[2], frame[1] + frame[3]};
          peach_layout::writeFrame(card, grown);
        }
      }
    }
  }
  if (rules & kListSeparator) {
    const double* memo = peach_layout::frameMemo(parentOf(slot));
    if (memo && !std::isnan(memo[1])) frame[1] = memo[1] - frame[3];
  }
  if (rules & kPlatformView) {
    // platform frames align in hosting coordinates; scrolling and presentation
    // transforms move the already aligned frame without changing its layout
    double x, y;
    hostingOrigin(slot, frame, x, y);
    frame[0] = frame[0] + grid(x) - x;
    frame[1] = frame[1] + grid(y) - y;
  }
  if (rules & kSnapped) {
    const auto snap = [](double value) {
      return std::floor(value * gScale + 0.5 + 1.0 / 1024) / gScale;
    };
    double x, y;
    hostingOrigin(slot, frame, x, y);
    const double left = snap(x);
    const double width = snap(x + frame[2]) - left;
    const auto cell = peach_layout::swiftUIListRenderFrameY(
        slot, frame[1], frame[1] + frame[3], 1.0 / gScale);
    const double top = snap(y);
    const double height = cell ? cell->bottom - cell->top : snap(y + frame[3]) - top;
    frame[0] = frame[0] + left - x;
    frame[1] = cell ? cell->top : frame[1] + top - y;
    frame[2] = width;
    frame[3] = height;
  }
}

}  // namespace

std::optional<peach_layout::VerticalFrame> peach_layout::swiftUIListRenderFrameY(
    int32_t slot, double top, double bottom, double pixel) {
  if (!(pixel > 0) || !std::isfinite(pixel)) return std::nullopt;
  const double halfPixel = pixel * 0.5;
  double raw = 0, precise = 0;
  if (!listCellOffset(parentOf(slot), halfPixel, raw, precise)) return std::nullopt;
  // the cell hosts render frames in points, before its position in the list is applied.
  const auto edge = [=](double value) {
    const double at = precise + restorePoint(value, halfPixel);
    return pixel * std::floor((at + halfPixel) / pixel) - raw;
  };
  return VerticalFrame{edge(top), edge(bottom)};
}

void peach_layout::useFrameRules(double scale) {
  gScale = scale;
  setFrameRules(placeFrame);
}
