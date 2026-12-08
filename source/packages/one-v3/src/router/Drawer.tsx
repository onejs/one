import { createContext, useContext, useEffect, useMemo, useState } from 'react'
import {
  NavigatorScreens,
  Protected,
  Screen,
  type LayoutNavigatorProps,
  type UseStackResult,
} from './Stack'
import { useTabLayout, useVisitedScreens } from './Tabs'

export interface UseDrawerResult extends UseStackResult {
  isOpen: boolean
  open(): void
  close(): void
  toggle(): void
}

const DrawerContext = /* @__PURE__ */ createContext<UseDrawerResult | undefined>(
  undefined,
)

export function useDrawer(): UseDrawerResult {
  const drawer = useContext(DrawerContext)
  if (!drawer) throw new Error('useDrawer must be used inside a Drawer navigator')
  return drawer
}

type DrawerProps = LayoutNavigatorProps & {
  defaultStatus?: 'open' | 'closed'
}

function DrawerLayout({ defaultStatus, ...props }: DrawerProps) {
  const { tabs, custom, navigation } = useTabLayout(props)
  const visited = useVisitedScreens(tabs?.value)
  const name = tabs?.value.focused.name
  const defaultOpen = defaultStatus === 'open'
  const [state, setState] = useState({ name, open: defaultOpen })
  if (state.name !== name) setState({ name, open: false })
  const open = state.name === name && state.open
  const focused = tabs?.value.focused.isFocused
  useEffect(() => {
    if (!focused || open === defaultOpen) return
    return navigation.subscribeBlocker(({ historyAction }) => {
      if (historyAction !== 'pop') return false
      setState({ name, open: defaultOpen })
      return true
    })
  }, [defaultOpen, focused, name, navigation, open])
  const value = tabs?.value
  const drawer = useMemo(
    () =>
      value && {
        ...value,
        isOpen: open,
        open: () => setState({ name, open: true }),
        close: () => setState({ name, open: false }),
        toggle: () => setState((current) => ({ name, open: !current.open })),
      },
    [name, open, value],
  )
  if (!drawer) return null
  return (
    <DrawerContext value={drawer}>
      {custom.length ? (
        custom
      ) : (
        <NavigatorScreens screens={visited} focused={drawer.focused} inactive="unmount" />
      )}
    </DrawerContext>
  )
}

export const Drawer = /* @__PURE__ */ Object.assign(DrawerLayout, {
  Screen,
  Protected,
})

export default Drawer
