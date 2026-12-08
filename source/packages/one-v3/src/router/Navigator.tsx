import { createContext, useContext, useMemo } from 'react'
import { useLayoutNavigation } from './hooks'
import { Slot, useRouteScope } from './routeContext'
import {
  Screen,
  useStackLayout,
  type LayoutNavigatorProps,
  type ScreenEntry,
} from './Stack'
import type { NavigatorState, NavigationRoute } from './navigationState'

type Navigation = ReturnType<typeof useLayoutNavigation>
type Descriptor = {
  route: NavigationRoute
  options: ScreenEntry['options']
  navigation: Navigation
  render(): ScreenEntry['element']
}

type NavigatorValue = {
  contextKey: string
  state: NavigatorState
  navigation: Navigation
  descriptorsRef: { current: Record<string, Descriptor> }
}

const NavigatorContext = /* @__PURE__ */ createContext<NavigatorValue | undefined>(
  undefined,
)

export function useNavigatorContext() {
  const value = useContext(NavigatorContext)
  if (!value) throw new Error('useNavigatorContext must be used within a Navigator')
  return value
}

function NavigatorSlot() {
  const context = useContext(NavigatorContext)
  const scope = useRouteScope()
  if (!context || scope?.chain[scope.depth]?.pattern !== context.contextKey)
    return <Slot />
  const route = context.state.routes[context.state.index]
  return route ? context.descriptorsRef.current[route.key]?.render() : null
}

function NavigatorLayout(props: LayoutNavigatorProps) {
  const { value: stack, config, layout, navigation } = useStackLayout(props)
  const view = useLayoutNavigation()
  const screens = stack?.screens
  const value = useMemo(() => {
    if (!screens) return undefined
    const state = view.getState()
    const descriptors: Record<string, Descriptor> = {}
    for (const route of state.routes) {
      const screen = screens.find((item) => item.key === route.key)
      if (!screen) continue
      descriptors[route.key] = {
        route,
        options: screen.options,
        navigation: {
          ...view,
          setOptions: (options) =>
            navigation.setOptions(Number(route.key), layout?.file, options),
        },
        render: () => screen.element,
      }
    }
    return {
      contextKey: view.getId() ?? '/',
      state,
      navigation: view,
      descriptorsRef: { current: descriptors },
    }
  }, [layout, navigation, screens, view])
  if (!value) return null
  return <NavigatorContext value={value}>{config.custom}</NavigatorContext>
}

export const Navigator = /* @__PURE__ */ Object.assign(NavigatorLayout, {
  Slot: NavigatorSlot,
  Screen,
})
