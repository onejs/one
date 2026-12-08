#ifndef PEACH_CORE_NODE_PROPS_RECORD_H_
#define PEACH_CORE_NODE_PROPS_RECORD_H_
#include "scene_snapshot.h"
#include <memory>
#include <array>
#include <vector>
namespace peach_core_scene {
struct PropBaseline { int key, value; };
struct ConnectedStyle { double owner; int style, padding=0; };
struct NodePropsRecord {
  using Baselines = std::vector<PropBaseline>;
  using Connected = std::vector<ConnectedStyle>;
  struct Overlays {
    std::shared_ptr<Baselines> baselines;
    std::shared_ptr<Connected> connected;
  };
  std::array<int,5> fields{};
  std::unique_ptr<Overlays> overlays;

  std::shared_ptr<Baselines> baselines() const {
    return overlays ? overlays->baselines : nullptr;
  }
  std::shared_ptr<Connected> connected() const {
    return overlays ? overlays->connected : nullptr;
  }
  std::shared_ptr<Baselines> ensureBaselines() {
    if (!overlays) overlays = std::make_unique<Overlays>();
    if (!overlays->baselines) overlays->baselines = std::make_shared<Baselines>();
    return overlays->baselines;
  }
  std::shared_ptr<Connected> ensureConnected() {
    if (!overlays) overlays = std::make_unique<Overlays>();
    if (!overlays->connected) overlays->connected = std::make_shared<Connected>();
    return overlays->connected;
  }
  void clearBaselines() {
    if (!overlays) return;
    if (overlays->connected) overlays->baselines.reset();
    else overlays.reset();
  }
  void clearConnected() {
    if (!overlays) return;
    if (overlays->baselines) overlays->connected.reset();
    else overlays.reset();
  }
  void write(SnapshotWriter& out) const {
    out.value(fields);
    const auto heldBaselines = baselines();
    const auto heldConnected = connected();
    out.value(bool(heldBaselines)); if (heldBaselines) out.vector(*heldBaselines);
    out.value(bool(heldConnected)); if (heldConnected) out.vector(*heldConnected);
  }
  void read(SnapshotReader& in) {
    fields=in.value<decltype(fields)>();
    if (in.value<bool>()) in.vector(*ensureBaselines());
    if (in.value<bool>()) in.vector(*ensureConnected());
  }
};
}
#endif
