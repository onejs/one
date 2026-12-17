#ifndef PEACH_PAINT_GLASS_AUTHOR_H_
#define PEACH_PAINT_GLASS_AUTHOR_H_

#include <cstdint>

// a node's liquid glass program, authored from its presented style: the
// material where its background would be, a container's members and their
// glassEffectID morph, merges, ghosts and the empty container's removed ids.
// the host supplies sampled guest values and external backdrop images.
namespace peach_paint { struct PaintValue; }
namespace peach_core_scene { struct InteractiveGlassGlow; }
namespace peach_glass_author {

constexpr int kFrameInputs = 1 << 5;
constexpr int kStyleInputs = kFrameInputs - 1;

// publishes the slot's glass program, or a container's empty morph program
void author(int slot);
bool materialDraws(int slot);
int materialCode(uint32_t field);
const peach_core_scene::InteractiveGlassGlow* carriedGlow(int slot, double (&shape)[5],
                                                          double (&origin)[2]);
bool displacement(int slot, double width, double height, double (&out)[13]);
void retireContainer(int slot);
void retire(int slot);

// glass-paint.ts and liquid-glass.ts queries, operations 8 and up of
// peach_paint_glass_query
double query(int operation, int slot, double a, double b, double c, double d);
double drawValue(int operation, const peach_paint::PaintValue& value, double a, double b, double c, double d);

}  // namespace peach_glass_author

#endif
