// the keys that move a highlight through a vertical list of enabled items, as
// menus and listboxes do. callers pass only the items a key may land on.

const KEYS = new Set(['ArrowDown', 'ArrowUp', 'Home', 'End', 'PageDown', 'PageUp'])

export function isListKey(key: string) {
  return KEYS.has(key)
}

// the index `key` moves to from `current` (-1 for none), or undefined when the
// key does not move. `page` is how many items a page key skips.
export function listIndex(
  key: string,
  count: number,
  current: number,
  { loop, page = 10 }: { loop: boolean; page?: number },
): number | undefined {
  if (!count || !KEYS.has(key)) return undefined
  const last = count - 1
  if (key === 'Home') return 0
  if (key === 'End') return last
  if (key === 'PageDown') return Math.min(last, Math.max(current, 0) + page)
  if (key === 'PageUp') return current < 0 ? 0 : Math.max(0, current - page)
  if (key === 'ArrowDown') {
    if (current < 0) return 0
    return current < last ? current + 1 : loop ? 0 : last
  }
  if (current < 0) return last
  return current > 0 ? current - 1 : loop ? last : 0
}

// how many items of `item`'s height fit in the scroll container at once
export function pageSize(container: HTMLElement, item: HTMLElement | undefined) {
  const height = item?.offsetHeight
  if (!height) return 10
  return Math.max(1, Math.floor(container.clientHeight / height) - 1)
}
