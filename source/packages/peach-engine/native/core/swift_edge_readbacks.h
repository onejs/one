#pragma once

#include "../layout/swift_layout.h"
#include "peach_core.h"

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>

namespace peach_swift_readbacks {

inline constexpr uint32_t kInputOperation = 16;
inline constexpr uint32_t kQueryOperation = 55;

struct Registration {
  uint32_t root = 0, layoutHandler = 0, layoutRevision = 0;
};

bool decode(std::span<const uint8_t> payload, Registration& registration);
peach_status stage(peach_txn* txn, peach_node node, std::span<const uint8_t> payload);

struct Route {
  uint32_t scope;
  uint64_t reference;
  const Registration& registration;
  int32_t (*receive)(void*, int32_t);
};

std::optional<Route> route(peach_node node);
peach_swift::Size customLayout(peach_swift::Tree& tree, int32_t slot,
                              peach_swift::Proposal proposal, const peach_rect* bounds,
                              peach_swift::CustomPlacementSink output = {});

enum GeometryReads : uint32_t {
  kLocalFrame = 1, kViewport = 2, kWindowFrame = 4, kScrollState = 8, kSafeArea = 16,
  kTracksReads = 32, kWindowSafeArea = 64
};

struct GeometryWindowSafeAreaSource {
  static constexpr uint64_t absorbedTop = 1;
  static constexpr uint64_t absorbedBottom = 4;
  static constexpr uint64_t hosted = 16;
  uint64_t host = 0, flags = 0;
  std::array<double, 4> insets{};
};

struct GeometryReader {
  uint32_t root, reads;
  // a fresh captured transform requests evaluation without changing its read mask.
  size_t windowSafeAreaOffset() const {
    return sizeof(GeometryReader) + (reads & kTracksReads ? sizeof(uint64_t) : 0);
  }
  size_t headerSize() const {
    return windowSafeAreaOffset() + (reads & kWindowSafeArea ? sizeof(GeometryWindowSafeAreaSource) : 0);
  }
};

struct GeometryViewport {
  uint32_t version, scrollCount;
  double width, height, top, left, bottom, right;
};

struct GeometryFrame {
  uint64_t reference;
  uint32_t root, version;
  double frame[4];
};

struct GeometryScroll {
  uint64_t reference;
  std::array<double, 2> offset, contentSize;
  std::array<double, 4> insets;
};

struct GeometrySafeArea {
  uint64_t reference;
  std::array<double, 4> insets;
};

static_assert(sizeof(GeometryReader) == 8);
static_assert(sizeof(GeometryWindowSafeAreaSource) == 48);
static_assert(sizeof(GeometryViewport) == 56);
static_assert(sizeof(GeometryFrame) == 48);
static_assert(sizeof(GeometryScroll) == 72);
static_assert(sizeof(GeometrySafeArea) == 40);

peach_status stageGeometryReader(peach_txn*, peach_node, std::span<const uint8_t>);
peach_status refineGeometryReaders(uint32_t scope, std::span<const uint8_t> rows, uint32_t count);
void geometryFrameChanged(peach_node);
bool tracksGeometrySafeArea();
void geometryLayoutChanged(int32_t slot, peach_swift::LayoutGeometry, peach_swift::Insets);
void restoreLayoutOrigin(peach_node node, int32_t slot, double* origin);
void geometrySourceChanged(peach_node, bool topologyChanged = false);
bool hasPendingGeometry();
std::span<const peach_node> updateGeometryRoots();
// lays out the node's root and delivers what its geometry readers read before returning
peach_status settleLayout(peach_node node);
void finishLayoutPass();
uint64_t layoutPassCount();

enum class Operation : uint32_t { size, place };

struct LayoutPacket {
  peach_swift::Proposal proposal;
  double x, y;
  peach_swift::Size size;
  uint32_t childCount;
  uint32_t reserved = 0;
};

// a hosted tree outside any scene runs its own layout handlers. they may measure text or another
// hosted view, so the text lock is free while one runs and held while a subview is measured.
struct DetachedLayouts {
  const void* handlers;
  int32_t (*run)(const void* handlers, uint32_t node, uint32_t operation, void* packet);
  std::unique_lock<std::mutex> textLock;
};
// negative when the handler refuses, 0 when the node has none
int32_t detachedLayout(peach_swift::Tree& tree, int32_t node, DetachedLayouts& layouts,
                       peach_swift::Proposal proposal, const peach_rect* bounds,
                       peach_swift::Size& size, peach_swift::CustomPlacementSink output = {});
bool answersDetached(const void* packet, size_t size);

enum class Query : uint32_t {
  measure, place, raster, rasterPixels, rasterSymbol, measureParagraph, layerPresentation, rasterNode, windowFrames, windowOrigin,
  geometryReads, canvasSymbol, toolbarItemFrame, hyphenation, dimensions, sheetFrames, layoutPass,
  layerAnimationKeyLimit, settleLayout
};

struct WindowFrame {
  uint64_t reference;
  double frame[4];
};
static_assert(sizeof(WindowFrame) == 40);

struct WindowOrigin {
  Query operation;
  uint32_t reserved;
  uint64_t reference;
  std::array<double, 4> revisions;
  double x, y;
};
static_assert(sizeof(WindowOrigin) == 64);

struct ParagraphPacket {
  Query operation;
  uint32_t lines;
  uint64_t root;
  double width;
};

struct RasterPacket {
  Query operation;
  uint32_t flags;  // bit 0 opaque, bits 1-2 color rendering mode
  uint64_t root;
  double width, height, scale;
};

struct RasterResult { uint32_t width, height, bytes; };
struct CanvasSymbolResult { double width, height; uint32_t bytes, reserved; };
struct RasterPixels { Query operation; uint32_t offset; };
struct RasterSymbol {
  Query operation;
  uint32_t reserved;
  double scale, offsetX, offsetY;
};

struct ChildPacket {
  Query operation;
  uint32_t index;
  peach_swift::Proposal proposal;
  double x, y, anchorX, anchorY;
  peach_swift::Size size;
};

peach_status query(uint32_t scope, ChildPacket& packet);
peach_status readQuery(uint32_t scope, void* bytes, size_t size);
bool active();

}  // namespace peach_swift_readbacks
