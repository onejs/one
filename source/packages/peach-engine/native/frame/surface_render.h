#ifndef PEACH_FRAME_SURFACE_RENDER_H_
#define PEACH_FRAME_SURFACE_RENDER_H_

// one surface's frame: the damage clip, the canvas setup, the root walk, the
// portal levels over their retained bases and the frame end. the armed frame
// (frame.cpp) and a client's render of a surface it holds both run it.

#include <array>
#include <cstdint>
#include <vector>
#include <cstddef>
#include <memory>

#include "../core/peach_core.h"

class SkCanvas;
class SkPicture;
class SkSurface;

namespace peach_render {

struct SurfaceRender {
  SkCanvas* canvas = nullptr;
  SkSurface* surface = nullptr;
  int root = -1;
  // 0 for a private pass, which repaints in full and keeps no damage
  int damageId = 0;
  double glassSurface = 0;
  int physicalWidth = 0;
  int physicalHeight = 0;
  double dpr = 1;
  double frameMs = 0;
  double epoch = 0;
  int walkFlags = 0;
  double paintStamp = 0;
  double layoutVersion = 0;
  double paintFloor = 0;
  double fontGeneration = 0;
  double glassEpoch = 0;
  double deviceScale = 0;
  double swiftUIOpacity = 1;
  // the client's font collection, which the walk shapes text with; 0 keeps
  // the collection setWalkFonts holds
  double fonts = 0;
  bool forceFull = false;
  // paints over a backing whose pixels did not change
  bool paintsOver = false;
  // the surface's raster is held: the root culls everything and no portal draws
  bool rasterHeld = false;
  float clear[4] = {0, 0, 0, 0};
  // starts from the page behind an app, which glass and blurs sample; 0 leaves the frame clear
  void startFrom(uint32_t page) {
    for (int lane = 0; page && lane < 4; ++lane) clear[lane] = (page >> (lane < 3 ? 16 - 8 * lane : 24) & 255) / 255.0f;
  }
  // the root's children walk from here; a root with a draw of its own walks
  // itself from the surface origin
  bool rootWalks = true;
  // a root that paints itself, as app container layers do
  int paintSelf = 0;
  double childX = 0;
  double childY = 0;
  // a client drives the frame: its walk context, bookkeeping and callbacks
  bool client = false;
  int imageOwner = 0;
  // a prewarm search, which classifies at its visits
  bool search = false;
  bool appMotion = false;
  bool census = false;
  int* clipReason = nullptr;
  std::vector<std::array<double, 5>>* levelClips = nullptr;
  // the zoom transition's snapshots ride the frame
  bool zoom = false;
  // app portals in paint order, a slot and a presentation level each, then
  // the portals of the windows over every level
  const std::vector<int32_t>* portals = nullptr;
  int top = 0;
  const std::vector<int32_t>* windows = nullptr;
  int shellOverlay = -1;
  const std::vector<int32_t>* excluded = nullptr;
  std::shared_ptr<const std::vector<int32_t>> excludedSlots;
};

inline constexpr int kMaxFrameSurfaces = 8;

struct PreparedFrameSurface {
  int root;
  double canvas;
  double surface;
  int damage;
  int width;
  int height;
  double dpr;
  double childX;
  double childY;
  int walkFlags;
  double fonts;
  double stamp;
  uintptr_t fontScope;
  uint8_t android;
  double deviceScale;
  double deviceWidth;
  double deviceHeight;
  uint32_t page;
};

extern std::array<PreparedFrameSurface, kMaxFrameSurfaces> preparedFrameSurfaces;

struct SurfaceRendered {
  bool painted = false;
  bool clipped = false;
  int clipOutcome = 0;
  bool fullImageHistory = false;
  int drawn = 0;
  int continues = 0;
  bool motion = false;
};

// prewarm result lane 5 distinguishes a missing source from work left in the walk.
inline constexpr double kPrewarmWaitingForLiveImage = 2;

const double* prewarmSurface(const SurfaceRender& frame, SkSurface* realize,
                             bool resumable, double reachX, double reachY,
                             double budgetMs, bool requireProgress,
                             unsigned surface, double generation);

SurfaceRendered renderSurface(const SurfaceRender& frame);

struct Raster {
  int width = 0, height = 0;
  std::vector<uint8_t> pixels;
};

struct RecordedChildren {
  double width = 0, height = 0;
  std::vector<uint8_t> bytes;
};

enum class RasterColorMode { nonLinear, linear, extendedLinear };
peach_status rasterizeChildren(int root, double scale, bool opaque, double fontProvider, Raster& out,
                               RasterColorMode mode = RasterColorMode::nonLinear);
peach_status rasterizePicture(const SkPicture&, const peach_rect& rect, double scale, Raster& out);
peach_status recordChildren(int root, double scale, double fontProvider, RecordedChildren& out);

enum class IsolatedPaint { filterInput, layerRoot, layerChild, layerContents };
// under the current canvas matrix, filterInput and layerRoot omit the node's filter, transform and opacity, while layerChild draws it as its parent would.
// layerContents walks the backing's children in paint order with the root's scroll offset.
// `excluded` node tags do not paint, and `input` adds walk inputs
void paintIsolatedNode(SkSurface& surface, int slot, double scale, bool dark, uintptr_t fontManager,
                       IsolatedPaint mode, double epoch = 0,
                       const std::vector<int32_t>& excluded = {}, uint32_t input = 0);
// a private full repaint of a surface root, as a capture draws it: no damage and nothing retained
void paintCaptureSurface(SkSurface& surface, int root, double scale, bool dark, uintptr_t fontManager,
                         const std::vector<int32_t>& excluded, uint32_t input, double epoch);

}  // namespace peach_render

#endif
