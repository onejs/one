#ifndef PEACH_SCENE_BOUNDS_H_
#define PEACH_SCENE_BOUNDS_H_

// a node's on-screen bounds from its scene lanes, the one implementation
// scene-table.ts, the animation step and the paint walk all read

#include "paint/damage.h"
#include "scene_table.h"

namespace peach_scene {

// a transform origin lane's mode, applied to the box it resolves against
double resolveOrigin(double mode, double value, double offset, double size);

// sceneTable.absolutePosition: the node's layout origin, plus its own
// translate when `self`, then every ancestor's origin minus its scroll plus
// its translate, stopping at a portal view, which adds its origin and translate
void absolutePosition(int slot, bool self, double& outX, double& outY,
                      bool ignorePresentation = false, ScreenPoint (*sticky)(int) = nullptr);

// the node's visual bounds: the layout box at its absolute position without
// its own translate, through its own ops about its transform origin. none for
// an empty or unplaced box, full for an unbounded transform. `outset` grows
// the box on every side before its ops, for ink a filter spreads past it
peach_damage::Damage boundsDamage(int slot, double outset = 0);

// the visual bounds of a box in the node's own coordinates, where its layout
// box is 0, 0, width, height: placed and transformed as boundsDamage places
// the layout box, for ink that reaches past some sides of it
peach_damage::Damage localDamage(int slot, double left, double top, double right,
                                 double bottom);

// node-local ink through every presented ancestor transform and content clip.
peach_damage::Damage visualDamage(int slot, double left, double top, double right,
                                  double bottom, bool clip = true, int isolatedRoot = -1);

// same as visualDamage, skipping `slot`'s own transform (for a box already in superlayer-aligned local space).
peach_damage::Damage visualDamageSkipSelf(int slot, double left, double top, double right,
                                          double bottom, bool clip = true);

peach_damage::Damage backingDamage(int slot, const peach_damage::Damage& local, int root);

// unmeasured clips leave damage intact
peach_damage::Damage clipToOverflowAncestors(int slot, peach_damage::Damage damage);

}  // namespace peach_scene

#endif  // PEACH_SCENE_BOUNDS_H_
