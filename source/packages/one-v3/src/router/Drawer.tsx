import { useEffect, useMemo, useState } from 'react'
import { DrawerControlsContext, NavigatorScreensContext } from './routeRenderContext'
import { NavigatorScreens, Protected, Screen, type LayoutNavigatorProps } from './Stack'
import { useTabLayout, useVisitedScreens } from './Tabs'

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
  const controls = useMemo(
    () => ({
      isOpen: open,
      open: () => setState({ name, open: true }),
      close: () => setState({ name, open: false }),
      toggle: () => setState((current) => ({ name, open: !current.open })),
    }),
    [name, open],
  )
  const value = tabs?.value
  if (!value) return null
  return (
    <DrawerControlsContext value={controls}>
      <NavigatorScreensContext value={value}>
        {custom.length ? (
          custom
        ) : (
          <NavigatorScreens
            screens={visited}
            focused={value.focused}
            inactive="unmount"
          />
        )}
      </NavigatorScreensContext>
    </DrawerControlsContext>
  )
}

export const Drawer = /* @__PURE__ */ Object.assign(DrawerLayout, {
  Screen,
  Protected,
})

export default Drawer
