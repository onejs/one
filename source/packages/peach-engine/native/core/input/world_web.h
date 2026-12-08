#pragma once

#include "../peach_core.h"

namespace peach::world {

// the tenant's table holds a function from the world module, which has its own
// linear memory. return values cross as scalars so neither heap borrows pointers.
enum class WebWorldOp : uint32_t { pointer, frame, detach, destroy, drain, cancel, presented };
using WebWorldCall = double (*)(uint32_t owner, WebWorldOp op, double a, double b, double c,
    double d, double e, double f, double g);

// binds a world player to a One node: the surface sends it the node's pointers and a frame per
// surface frame, and uri (a live image key, or null) paints its output at the node
peach_status attachOneWorld(peach_node node, uint32_t owner, WebWorldCall call, const char* uri);
// asks the node's surface for a frame, or detaches the player
peach_status wakeOneWorld(peach_node node, uint32_t owner, bool detach);

}
