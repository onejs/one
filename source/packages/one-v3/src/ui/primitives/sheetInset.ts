// how far a sheet stays from each edge of the screen. an edge with no inset is
// attached: the sheet meets it, and at the bottom its surface runs on past the
// edge, beneath an on-screen keyboard and the browser's own toolbar. `keyboard`
// is the bottom inset while a keyboard is up, so a floating sheet docks onto the
// keyboard unless it asks to float above it too. UIKit's partial-height sheets
// sit 8pt in from the left, right and bottom and attach under the keyboard.

export type SheetInsetValue = number | string
export type SheetInsetSide = 'top' | 'right' | 'bottom' | 'left'
export type SheetInset =
  | SheetInsetValue
  | (Partial<Record<SheetInsetSide, SheetInsetValue>> & { keyboard?: SheetInsetValue })

type SheetInsets = Record<SheetInsetSide | 'keyboard', number>

export const SHEET_INSET_SIDES = ['top', 'right', 'bottom', 'left'] as const
const INSETS = [...SHEET_INSET_SIDES, 'keyboard'] as const

// registered, so a theme's `max(8px, env(safe-area-inset-bottom))` reads back in
// pixels, and not inherited, so a sheet opened from inside another starts attached
export const SHEET_INSET_CSS = INSETS.map(
  (side) =>
    `@property --sheet-inset-${side}{syntax:'<length>';inherits:false;initial-value:0px}`,
).join('')

function length(value: SheetInsetValue) {
  return typeof value === 'number' ? `${value}px` : value
}

// the custom properties an `inset` prop sets; a side it leaves out keeps what the
// app's css gives it
export function sheetInsetStyle(inset: SheetInset | undefined) {
  if (inset === undefined) return undefined
  const style: Record<string, string> = {}
  if (typeof inset === 'object') {
    for (const side of INSETS) {
      const value = inset[side]
      if (value !== undefined) style[`--sheet-inset-${side}`] = length(value)
    }
  } else {
    for (const side of SHEET_INSET_SIDES) style[`--sheet-inset-${side}`] = length(inset)
  }
  return style
}

export function readSheetInsets(viewport: HTMLElement): SheetInsets {
  const style = getComputedStyle(viewport)
  const pixels = (side: (typeof INSETS)[number]) =>
    Math.max(0, parseFloat(style.getPropertyValue(`--sheet-inset-${side}`)) || 0)
  return {
    top: pixels('top'),
    right: pixels('right'),
    bottom: pixels('bottom'),
    left: pixels('left'),
    keyboard: pixels('keyboard'),
  }
}
