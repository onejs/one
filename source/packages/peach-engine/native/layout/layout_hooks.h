#pragma once

#include <cstdint>
#include "../core/peach_core.h"

namespace peach_layout {

struct ControllerHooks {
  void (*onNodeLayout)(peach_node node, int slot) = nullptr;
  double (*swiftKeyboardInset)(int32_t slot, double height) = nullptr;
  bool (*nativeSheetIsOpenDuoFor)(peach_node node) = nullptr;
};

ControllerHooks& controllerHooks();

}  // namespace peach_layout
