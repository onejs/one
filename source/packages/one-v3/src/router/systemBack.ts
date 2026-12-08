import { routeChain, stackFrames } from './stackState'
import type { Navigation } from './navigation'

// the system back (android's back key and gesture) goes to the innermost navigator that can
// take it, as React Navigation routes it: a stack pops its top screen and keeps the other
// tabs' history, and tabs return to their first tab before passing back to their parent.
export function systemBack(navigation: Navigation): (() => void) | undefined {
  const state = navigation.getSnapshot()
  const active = state.entries[state.index]
  const match = active.intercept ? undefined : active.location.match
  const layouts = match ? routeChain(match.route).slice(0, -1) : []
  if (!layouts.some((layout) => navigation.tabsBack(layout)))
    return navigation.canGoBack() ? navigation.back : undefined
  for (let depth = layouts.length - 1; depth >= 0; depth--) {
    const layout = layouts[depth]
    const tabs = navigation.tabsBack(layout)
    if (tabs) {
      const back = tabs()
      if (back) return back
      continue
    }
    const target = stackFrames(state, layout, active).at(-2)?.entry
    if (!target) continue
    const removed = new Set<number>()
    for (const entry of state.entries.slice(
      state.entries.indexOf(target) + 1,
      state.index + 1,
    )) {
      const owners = entry.location.match?.route.layouts
      if (
        !owners?.some(
          (owner) => owner.file === layout.file && owner.pattern === layout.pattern,
        )
      )
        continue
      removed.add(entry.key)
      removed.add(entry.tabEntryKey ?? entry.key)
    }
    return () => navigation.dismissTabEntries(removed, target, false)
  }
}
