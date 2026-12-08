// iOS Safari paints the screen behind its floating toolbar in one color. it hit
// tests the middle of the page's bottom edge and takes the background of the
// fixed element it finds there, when that spans the width and is over 10px tall.
// it passes over a scroller with no background of its own, so it never finds a
// sheet's panel, and the screen under an attached sheet shows the dimmed page: a
// seam where the sheet should run on. this edge lies under the panel along the
// bottom of the screen for Safari to find, in the panel's color. it is close to
// transparent, since Safari takes the color at full strength from anything it
// can see at all, and the panel covers it but for a frame as it arrives.

const supported =
  typeof CSS !== 'undefined' && CSS.supports('-webkit-touch-callout', 'none')

export const TOOLBAR_EDGE_HEIGHT = 12

export const TOOLBAR_EDGE_CSS =
  `[data-one-sheet-edge]{position:fixed;bottom:0;height:${TOOLBAR_EDGE_HEIGHT}px;` +
  'opacity:.12;pointer-events:none;display:none}'

// `panel` is the sheet covering the bottom edge of the screen, or null when none does
export function tintToolbar(edge: HTMLElement, panel: HTMLElement | null) {
  if (!supported) return
  const { style } = edge
  if (!panel) {
    if (style.display) style.display = ''
    return
  }
  // the panel lies in a scroller that spans the screen, so its offset is its place
  const next = {
    display: 'block',
    left: `${panel.offsetLeft}px`,
    width: `${panel.offsetWidth}px`,
    backgroundColor: getComputedStyle(panel).backgroundColor,
  }
  if (style.display !== next.display) style.display = next.display
  if (style.left !== next.left) style.left = next.left
  if (style.width !== next.width) style.width = next.width
  if (style.backgroundColor !== next.backgroundColor)
    style.backgroundColor = next.backgroundColor
}
