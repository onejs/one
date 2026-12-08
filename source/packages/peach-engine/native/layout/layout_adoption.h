#pragma once
#include "../core/host_handle.h"
namespace peach_layout_adoption {
// entry, node and host are borrowed handles: the presentation lane's entry, its
// node and the handback host
int presentationLayout(int slot, peach_handle entry, peach_handle node, peach_handle host);
void retire(int slot);
bool hasAny();
}
