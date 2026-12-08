#pragma once

namespace peach_paint {

using MenuPaintStyleChangedFn = void (*)(int slot);
void setMenuPaintStyleChangedHook(MenuPaintStyleChangedFn hook);

}  // namespace peach_paint
