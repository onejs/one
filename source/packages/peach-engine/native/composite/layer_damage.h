#pragma once

#include "../core/host_handle.h"
#include "../core/peach_core.h"
#include "../paint/damage.h"
#include <span>

namespace peach_composite {
bool presentationLayerHosted(int slot);
bool damagePromotedContents(int owner, int slot, const peach_damage::Damage& local);
void damagePromotedSubtree(int owner, int slot);
bool damageChrome(int owner, int accumulator, int slot, const peach_damage::Damage& local);
bool updateScrollIndicatorChrome(int owner, int slot);
void retirePresentationBoundary(peach_node node);
enum class PresentationPaintCause { handback, retired };
// `source` is the borrowed handle of the node object the report names
void invalidatePresentationPaint(peach_node node, peach_handle source, PresentationPaintCause cause);
bool animatedLayerChangesPaint(peach_node node, bool wasLayer, std::span<const double> fields);
peach_damage::Damage layerPaintDamage(int slot, bool clip);
peach_damage::Damage joinLayerInkDamage(int slot, peach_damage::Damage bounds);
int appendLayerOwnDamage(int batch, int slot, bool keep, const peach_damage::Damage& box);
void publishLayerDamage(int slot, int id, bool keep,
    const peach_damage::Damage& before, const peach_damage::Damage& after);
enum SurfaceChange : int {
  kAnimatedChange = 1, kPaintNeeded = 2, kLayoutOwned = 4, kLayoutNeeded = 8, kWake = 16,
};
// `host` is a borrowed handle; these call its feedback and paintContext members
void publishSurfaceFeedback(peach_handle host, int surface, int flags);
void publishPresentationPaintContext(peach_handle host);

// `slot` is the scene slot of the animated node
void publishPresentationDamage(int owner, int surface, int slot,
    const peach_damage::Damage& before, int layout, bool keep, peach_handle host);
int appendLayerSubtreeDamage(int batch, int slot, bool keep, int covered);
}
