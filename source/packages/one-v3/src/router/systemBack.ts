import { connectAndroidBack } from '@one/runtime/android/navigation'
import { routeChain, stackFrames } from './stackState'
import type { Entry, Navigation } from './navigation'

interface SystemBack {
  // when it pops a stack, the keys of the screen that goes and of the one it goes back to
  from?: string
  screen?: string
  removed: readonly Entry[]
  // a pop android has already made only updates the router
  run(completedNatively: boolean): void
}

// the system back (android's back key and gesture) goes to the innermost navigator that can
// take it, as React Navigation routes it: a stack pops its top screen and keeps the other
// tabs' history, and tabs return to their first tab before passing back to their parent.
function systemBack(navigation: Navigation): SystemBack | undefined {
  const state = navigation.getSnapshot()
  const active = state.entries[state.index]
  const match = active.intercept ? undefined : active.location.match
  const layouts = match ? routeChain(match.route).slice(0, -1).reverse() : []
  if (!layouts.some((layout) => navigation.tabsBack(layout))) {
    if (!navigation.canGoBack()) return
    const previous = state.entries[state.index - 1]
    const frames = layouts
      .map((layout) => stackFrames(state, layout, active).slice(-2))
      .find((frames) => frames.length === 2)
    const pops = frames?.[0].entry === previous ? frames : undefined
    return {
      from: pops && String(pops[1].key),
      screen: pops && String(pops[0].key),
      removed: [active],
      run: (completedNatively) =>
        completedNatively ? navigation.completeNativeDismiss(1) : navigation.back(),
    }
  }
  for (const layout of layouts) {
    const tabs = navigation.tabsBack(layout)
    if (tabs) {
      const back = tabs()
      if (back) return { removed: [], run: back }
      continue
    }
    const [target, top] = stackFrames(state, layout, active).slice(-2)
    if (!top) continue
    const removed = state.entries
      .slice(state.entries.indexOf(target.entry) + 1, state.index + 1)
      .filter((entry) =>
        entry.location.match?.route.layouts.some(
          (owner) => owner.file === layout.file && owner.pattern === layout.pattern,
        ),
      )
    const keys = new Set(
      removed.flatMap((entry) => [entry.key, entry.tabEntryKey ?? entry.key]),
    )
    return {
      from: String(top.key),
      screen: String(target.key),
      removed,
      run: (completedNatively) =>
        navigation.dismissTabEntries(keys, target.entry, completedNatively),
    }
  }
}

export function connectSystemBack(
  navigation: Navigation,
  handlers?: { listening(): boolean; press(): void },
) {
  const press = () => {
    const action = systemBack(navigation)
    action?.run(false)
    return action !== undefined
  }
  const back = connectAndroidBack(
    () => systemBack(navigation),
    (action) =>
      !!handlers?.listening() ||
      !!action?.removed.some(({ key }) => navigation.mayHoldRemoval(key)),
    handlers?.press ?? press,
  )
  const unsubscribe = navigation.subscribe(back.changed)
  const unsubscribeRemoval = navigation.subscribeRemovalHold(back.changed)
  return {
    press,
    changed: back.changed,
    remove() {
      unsubscribe()
      unsubscribeRemoval()
      back.remove()
    },
  }
}
