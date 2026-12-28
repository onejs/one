#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "../peach_core_mount.h"

struct peach_core;
struct peach_rect;
namespace peach_damage { struct Damage; }
namespace peach_core_impl {
struct LayerStream;
// framed: the node's attachment draws in the node's frame alone. field and control: tab reaches it, and a person types
// into it or not
enum class LayerPlatformFact : uint8_t {
  attachment = 1, input = 2, placement = 4, capture = 8, framed = 16, field = 32, control = 64,
};
void layersSetPlatformFact(peach_core*, peach_node, LayerPlatformFact, bool present);
void layersSetPlatformAttachments(peach_core*, std::span<const peach_node>);
bool layersHavePlatformAttachments(peach_core*);
bool layersHasPlatformFact(peach_core*, peach_node, LayerPlatformFact);
void layersSetAccessibilityClient(peach_core*, peach_surface, bool attached);
bool layersPending(peach_core* core);
#if defined(__APPLE__)
int layersListRowExtent(peach_core* core, int row, peach_rect& frame);
bool layersListPreparationPending(peach_core* core);
void layersSetListPreparationPending(peach_core* core, bool pending);
#endif
#if defined(__APPLE__)
bool layersNeedInputView(peach_core* core, int slot);
bool layersNodeCulled(peach_core* core, int slot);
#endif
// what the android mount has to read again: the node, something under it, or all of its subtree
constexpr uint8_t kMountSelf = 1, kMountInside = 2, kMountSubtree = 4;
void mountChanged(peach_core* core, int slot, uint8_t change);
void layersChanged(peach_core* core, int slot);
std::optional<std::array<double, 4>> layersFillInsets(peach_core*, int slot);
// whether something has the focus, from which tab reaches controls that the host holds
bool layersWatchTabStops(peach_core* core);
// asks for a frame where the host holds such controls
void layersFocusMoved(peach_core* core);
// tab reaches another control now, or passes one that it reached. what changes while nothing has the focus is read once
// something gets it
void layersTabStopsChanged(peach_core* core);
std::array<peach_node, 4> layersTabNeighbors(peach_core*);
void layersAppearanceChanged(peach_core* core, int slot);
void layersHitChanged(peach_core* core, int slot);
void layersPaintChanged(peach_core* core, int slot);
void layersProjectedPlacementChanged(peach_core* core, int slot);
void layersInlineTintChanged(peach_core* core, int slot);
void layersTransformChanged(peach_core* core, int slot);
void layersNativeScrolled(peach_core* core, int slot, double x, double y);
void layersObserveNativeScroll(peach_core* core, bool paint, bool virtualViews);
void layersDetachForRetirement(peach_core* core, uint64_t root);
bool layersAwaitRetirement(peach_core* core, uint64_t node);
void layersRetire(peach_core* core, int slot);
// a scroll container's layer_tree.h kOpScrollNode values for the layer node, ScrollValue then its
// snap offsets with the live slots unset; empty when the slot does not scroll
void scrollNodeValues(peach_core* core, int slot, double node, std::vector<double>& out);
void layersDestroy(peach_core* core);
bool layersDrawsContent(peach_core* core, peach_node node);
// the node has an effect that only the core's own painter draws, never a platform view
bool layersPaintEffect(peach_core* core, int slot);
// the axis a platform scroll view moves this css scroller on (0 x, 1 y, 2 both), or -1. its style alone
// decides, since the view is made for the axis, and a drag on it ends with the view
int hostedCssScrollAxis(peach_core* core, int slot);
// a right-to-left scroller's offset runs 0 to -max; its scroll view counts 0 to max from the left
double hostedCssScrollOrigin(peach_core* core, int slot);
bool layersDrawsNode(peach_core* core, peach_node node);
// whether an element is too far from its scroller's window to keep a view, as the last
// peach_layers_read left it, and a count that moves on whenever that changes for any
bool layersNodeFar(peach_core* core, int slot);
uint64_t layersFarRevision(peach_core* core);
// where what is below an element shows, and a little around it. sight is that of the element around it
peach_damage::Damage layersSight(peach_core* core, int slot, const peach_damage::Damage& sight);
bool layersInSight(peach_core* core, int slot, const peach_damage::Damage& sight);
// an element out of sight may have no view: a far one, and a near one whose view is still to be made
bool layersOutOfSight(peach_core* core, int slot);
// whether the page has a scroller, whose far elements a host needs no view for
bool layersScroll(peach_core* core);
// whether the host has a surface to draw a scroller's effects on
void layersSetDrawn(peach_core* core, bool drawn);
// what still moves or loads on its way to an end, empty once the surface rests. animations that
// repeat forever are left out, since a test waiting for them would never go on
std::string unsettled(peach_core* core, peach_surface surface, bool images = true);
// true leaves a child and everything under it as the host last read them
using MountSame = bool (*)(void* user, int slot, int parent);
// true leaves a child and everything under it out, so the host has none of them
using MountSkip = bool (*)(void* user, int slot, const peach_damage::Damage& sight);
// hit fills each record's PEACH_MOUNT_HIT bits; a host that hit tests through the core leaves them 0
peach_status readMount(peach_core* core, peach_surface surface, peach_mount_visit visit,
    void* user, bool drawnScopes, bool hit, MountSame same = nullptr, MountSkip skip = nullptr);
}
