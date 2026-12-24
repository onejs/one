import { createContext, type ReactElement, type ReactNode } from 'react'
import {
  layoutDepth,
  layoutInstanceId,
  layoutScreenAtLocation,
  routeChain,
  screenName,
  type StackFrame,
} from './stackState'
import type { Entry, NavigationState } from './navigation'
import type { RouteScope, RouteViewProps } from './routeContext'
import type { ScreenEntry, ScreenOptions } from './Stack'
import type { RouteModule } from '@one/route-manifest'
import type { RouteParams } from '@one/route-manifest/match'

interface TabsStackPartition {
  rootFrames: StackFrame[]
  tabsFrameIndex: number
  activeTab: string | undefined
  tabActiveEntry: Map<string, Entry>
  tabSiblingFrames: Map<string, StackFrame[]>
}

export interface ParentTabStack {
  stagedCard?: ScreenEntry
  tabsLayoutFile: string | undefined
  activeTab: string | undefined
  tabActiveEntry: ReadonlyMap<string, Entry>
  adoptedScreensByTab: ReadonlyMap<string, readonly ScreenEntry[]>
  registerTabsLayout(frameKey: number, tabsLayout: RouteModule): () => void
  dismissAdopted(
    tabName: string,
    targetScreenKey: string,
    completedNatively: boolean,
  ): void
  dismissTabToRoot(tabName: string): void
}

export interface NestedTabStack {
  stagedCard?: ScreenEntry
  tabName: string
  tabDepth: number
  tabLayoutFile: string
  rootOptions: ScreenOptions
  adoptedScreens: readonly ScreenEntry[]
  dismissAdopted(targetScreenKey: string, completedNatively: boolean): void
  wrapSlot?: (outlet: ReactElement<RouteViewProps>, scope: RouteScope) => ReactNode
}

export const TabStackAdoptionEnabledContext = /* @__PURE__ */ createContext(false)
export const ParentTabStackContext = /* @__PURE__ */ createContext<
  ParentTabStack | undefined
>(undefined)
export const NestedTabStackContext = /* @__PURE__ */ createContext<
  NestedTabStack | undefined
>(undefined)

function sameParameter(a: RouteParams[string], b: RouteParams[string]) {
  return Array.isArray(a)
    ? Array.isArray(b) &&
        a.length === b.length &&
        a.every((value, index) => value === b[index])
    : a === b
}

function sameRouteModule(a: RouteModule, b: RouteModule) {
  return a.file === b.file && a.pattern === b.pattern
}

function pushStackFrame(
  frames: StackFrame[],
  entry: Entry,
  name: string,
  depth: number,
  chain: readonly RouteModule[],
  childLayout: string | undefined,
  previousLayout: string | undefined,
) {
  const tabEntryKey = entry.tabEntryKey
  const restored =
    tabEntryKey === undefined
      ? -1
      : frames.findIndex(
          (frame) =>
            frame.key === tabEntryKey ||
            (frame.entry.tabEntryKey ?? frame.entry.key) === tabEntryKey,
        )
  if (restored >= 0) {
    const [frame] = frames.splice(restored, 1)
    frames.push({ ...frame, entry, chain })
    return
  }
  const previous = frames.at(-1)
  if (previous && childLayout !== undefined && childLayout === previousLayout) {
    frames[frames.length - 1] = { ...previous, entry, chain }
  } else {
    frames.push({ key: entry.key, name, entry, depth, chain })
  }
}

export function partitionTabsStack(
  state: NavigationState,
  layout: RouteModule,
  active: Entry,
  screenKey: number | undefined,
  tabsLayout: RouteModule,
  staysInParentStack: (entry: Entry, name: string) => boolean,
): TabsStackPartition {
  const rootFrames: StackFrame[] = []
  const tabActiveEntry = new Map<string, Entry>()
  const tabSiblingFrames = new Map<string, StackFrame[]>()
  const tabPreviousLayout = new Map<string, string | undefined>()
  const entryTabOwner = new Map<number, string>()

  const limit = state.entries.findIndex((entry) => entry.key === active.key)
  const first =
    screenKey === undefined
      ? 0
      : state.entries.findIndex((entry) => entry.key === screenKey)
  const entries =
    limit === -1 ? [active] : state.entries.slice(Math.max(0, first), limit + 1)
  const keys = layout.segments.flatMap((segment) =>
    'name' in segment ? [segment.name] : [],
  )
  const currentParams = active.location.match?.params ?? {}

  let tabsFrameIndex = -1
  let tabsInstance: string | undefined
  let activeTab: string | undefined
  let previousRootLayout: string | undefined

  for (const entry of entries) {
    if (entry.intercept) continue
    const match = entry.location.match
    if (!match) continue
    if (keys.some((key) => !sameParameter(currentParams[key], match.params[key])))
      continue
    const parent = layoutDepth(match.route.layouts, layout)
    if (parent < 0) continue

    const chain = routeChain(match.route)
    const depth = parent + 1
    const child = chain[depth]
    const name = screenName(layout, child)
    const childLayout =
      depth < chain.length - 1 ? layoutInstanceId(child, match.params) : undefined

    const hasScreenAboveTabs =
      tabsFrameIndex >= 0 && rootFrames.length > tabsFrameIndex + 1

    if (
      sameRouteModule(child, tabsLayout) &&
      (!hasScreenAboveTabs || childLayout === tabsInstance)
    ) {
      const tabName = layoutScreenAtLocation(tabsLayout, entry.location, currentParams)
      if (tabsFrameIndex < 0) {
        tabsFrameIndex = rootFrames.length
        rootFrames.push({ key: entry.key, name, entry, depth, chain })
      } else {
        // resume the mounted tabs when a route in them is opened from a covering screen.
        rootFrames.length = tabsFrameIndex + 1
        const existing = rootFrames[tabsFrameIndex]
        rootFrames[tabsFrameIndex] = { ...existing, entry, chain }
      }
      tabsInstance = childLayout
      previousRootLayout = childLayout
      if (tabName !== undefined) {
        activeTab = tabName
        entryTabOwner.set(entry.key, tabName)
        if (entry.tabEntryKey !== undefined) entryTabOwner.set(entry.tabEntryKey, tabName)
        tabActiveEntry.set(tabName, entry)
        // returning directly to a route inside the tab clears any siblings that were pushed over it.
        if (tabSiblingFrames.has(tabName)) {
          tabSiblingFrames.set(tabName, [])
          tabPreviousLayout.set(tabName, undefined)
        }
      }
      continue
    }

    if (tabsFrameIndex >= 0 && !hasScreenAboveTabs && !staysInParentStack(entry, name)) {
      const restoredOwner =
        entry.tabEntryKey !== undefined ? entryTabOwner.get(entry.tabEntryKey) : undefined
      const ownerTab = restoredOwner ?? activeTab
      if (ownerTab !== undefined) {
        activeTab = ownerTab
        entryTabOwner.set(entry.key, ownerTab)
        if (entry.tabEntryKey !== undefined)
          entryTabOwner.set(entry.tabEntryKey, ownerTab)
        let siblings = tabSiblingFrames.get(ownerTab)
        if (!siblings) {
          siblings = []
          tabSiblingFrames.set(ownerTab, siblings)
        }
        pushStackFrame(
          siblings,
          entry,
          name,
          depth,
          chain,
          childLayout,
          tabPreviousLayout.get(ownerTab),
        )
        tabPreviousLayout.set(ownerTab, childLayout)
        tabActiveEntry.set(ownerTab, entry)
        continue
      }
    }

    pushStackFrame(rootFrames, entry, name, depth, chain, childLayout, previousRootLayout)
    previousRootLayout = childLayout
  }

  return {
    rootFrames,
    tabsFrameIndex,
    activeTab,
    tabActiveEntry,
    tabSiblingFrames,
  }
}
