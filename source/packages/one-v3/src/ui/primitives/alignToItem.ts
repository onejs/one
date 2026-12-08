import { laidOutRect } from './glide'

// placement measures live layout once, in the task that opens the popup, so
// both run before its first paint, while its opening motion may still scale it

// scrolls `list` the least distance that shows all of `item`
export function revealInList(list: HTMLElement, item: HTMLElement) {
  const box = list.getBoundingClientRect()
  const rect = item.getBoundingClientRect()
  if (rect.top < box.top) list.scrollTop -= box.top - rect.top
  else if (rect.bottom > box.bottom) list.scrollTop += rect.bottom - box.bottom
}

// `element`'s box inside `popup` as laid out, the popup's motion undone
function laidOutIn(popup: HTMLElement, element: HTMLElement) {
  const shown = popup.getBoundingClientRect()
  const box = laidOutRect(popup)
  const kx = shown.width / box.width || 1
  const ky = shown.height / box.height || 1
  const rect = element.getBoundingClientRect()
  return {
    left: box.left + (rect.left - shown.left) / kx,
    top: box.top + (rect.top - shown.top) / ky,
    height: rect.height / ky,
  }
}

export type AlignedPlacement = {
  top: number
  left: number
  maxHeight: number
  minWidth: number
  scrollTop: number
}

// places a popup so `item` lies over `target`, as a native select opens with its
// selected option over the value: `popup` is open and laid out anywhere, and
// `list` is its scroll container. the popup stays `margin` inside the viewport
// and the list scrolls where the popup is cut. undefined where too little of the
// list would show or the page is pinch zoomed; the caller places it anchored.
// the popup is at least wide enough to cover `cover` (the whole trigger).
export function alignToItem({
  popup,
  list,
  item,
  target,
  cover = target,
  margin = 8,
  minHeight = 100,
}: {
  popup: HTMLElement
  list: HTMLElement
  item: HTMLElement
  target: HTMLElement
  cover?: HTMLElement
  margin?: number
  minHeight?: number
}): AlignedPlacement | undefined {
  if (window.visualViewport && window.visualViewport.scale !== 1) return undefined
  const viewWidth = document.documentElement.clientWidth
  const viewHeight = window.innerHeight
  list.scrollTop = 0
  const popupRect = laidOutRect(popup)
  const itemRect = laidOutIn(popup, item)
  const targetRect = target.getBoundingClientRect()
  if (targetRect.top < margin || targetRect.bottom > viewHeight - margin) return undefined
  const contentHeight = popupRect.height - list.clientHeight + list.scrollHeight
  const itemCenter = itemRect.top + itemRect.height / 2 - popupRect.top
  const centered = targetRect.top + targetRect.height / 2 - itemCenter
  const scrollTop = Math.max(0, margin - centered)
  const top = Math.max(centered, margin)
  const maxHeight = Math.min(contentHeight - scrollTop, viewHeight - margin - top)
  if (maxHeight < Math.min(contentHeight, minHeight)) return undefined
  const coverRect = cover.getBoundingClientRect()
  const aligned = targetRect.left - (itemRect.left - popupRect.left)
  const room = viewWidth - 2 * margin
  const minWidth = Math.min(coverRect.right - Math.min(aligned, coverRect.left), room)
  const width = Math.min(Math.max(popupRect.width, minWidth), room)
  const left = Math.max(Math.min(aligned, viewWidth - margin - width), margin)
  return { top, left, maxHeight, minWidth, scrollTop }
}

// scrolls `list` so `item` sits level with `target` again, after the popup's
// own parts (scroll arrows) moved the list; returns the distance the scroll
// could not take, which the caller takes off the popup's height or top
export function keepOver(
  popup: HTMLElement,
  list: HTMLElement,
  item: HTMLElement,
  target: HTMLElement,
) {
  const itemRect = laidOutIn(popup, item)
  const targetRect = target.getBoundingClientRect()
  const want =
    itemRect.top + itemRect.height / 2 - (targetRect.top + targetRect.height / 2)
  const before = list.scrollTop
  list.scrollTop += want
  const left = Math.round(want - (list.scrollTop - before))
  return Math.abs(left) < 1 ? 0 : left
}
