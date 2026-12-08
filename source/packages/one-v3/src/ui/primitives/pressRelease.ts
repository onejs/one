const DRAG_DISTANCE = 8
const HOLD_TIME = 400

// as a native menu does, a release that dragged or held picks the item under it and
// one outside the trigger and popup cancels; `released` runs before the click it makes
export function followPress(
  down: { clientX: number; clientY: number; timeStamp: number },
  trigger: Element,
  popup: () => Element | null,
  on: {
    item: string
    pick: (item: HTMLElement, up: PointerEvent) => void
    cancel: () => void
    released: () => void
  },
) {
  const onUp = (up: PointerEvent) => {
    window.removeEventListener('pointerup', onUp, true)
    on.released()
    const moved = Math.hypot(up.clientX - down.clientX, up.clientY - down.clientY)
    if (moved < DRAG_DISTANCE && up.timeStamp - down.timeStamp < HOLD_TIME) return
    const box = popup()
    const target = up.target instanceof Element ? up.target : null
    const item = target?.closest<HTMLElement>(on.item)
    if (item && box?.contains(item)) on.pick(item, up)
    else if (target && !box?.contains(target) && !trigger.contains(target)) on.cancel()
  }
  window.addEventListener('pointerup', onUp, true)
}
