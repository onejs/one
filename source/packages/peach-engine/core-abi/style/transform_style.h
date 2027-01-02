#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include "../peach_core_closure.h"

struct peach_core;
struct peach_closure_style_entry;

namespace peach_core_impl {

struct TransformStyles;
using TransformMatrix = std::array<double, 16>;

TransformStyles* transformStylesCreate();
void transformStylesDestroy(TransformStyles* styles);

bool transformStyleOwns(const peach_closure_style_entry& entry);
bool transformStyleValid(const peach_closure_style_entry& entry);
void transformStyle(peach_core* core, int slot, const peach_closure_style_entry& entry, bool replace);
void transformStyleReplace(peach_core* core, int slot, std::span<const peach_style_entry> entries);
bool transformStyleRetainsImagePaint(peach_core* core, int slot);
void transformStyleCommit(peach_core* core, int slot, bool placementOnly = false,
                          bool deferPaint = true);
void transformStylePrepareLayout(peach_core* core, int slot, bool reparented);
bool setCssStyleContainingBlock(peach_core* core, int slot, bool enabled);
void transformStyleScroll(peach_core* core, int slot);
void transformStyleLayout(peach_core* core, int slot);
void transformStyleAdopt(peach_core* core, int slot);
void transformStyleRetire(peach_core* core, int slot);
void transformStyleAnchor(peach_core* core, int slot);
void transformStyleMotion(peach_core* core, int slot, peach_motion_property property,
                          std::optional<double> value);
bool transformStyleChannel(peach_core* core, int slot, size_t index, std::optional<double> value);
void transformStyleChannelsChanged(peach_core* core, int slot);
const double* transformStyleMatrix(peach_core* core, int slot);
// the transform-origin in the node's own coordinates, when the node has a transform record
bool transformStyleOrigin(peach_core* core, int slot, double* origin);
bool transformStyleSingular(peach_core* core, int slot);
bool transformStylePreservesDepth(peach_core* core, int slot);
bool transformStyleDepthMatrix(peach_core* core, int slot, double* result);
bool transformStyleDepthHit(peach_core* core, int slot, const TransformMatrix* parent,
    double offsetX, double offsetY, TransformMatrix& matrix, double& x, double& y, double& depth);
bool transformStyleHidesBackface(peach_core* core, int slot);
bool transformStyleLocalPoint(void* user, int slot, double& x, double& y);

}  // namespace peach_core_impl
