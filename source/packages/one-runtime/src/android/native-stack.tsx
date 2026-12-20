import {
  useContext,
  useLayoutEffect,
  useRef,
  useState,
  type ComponentProps,
  type ReactNode,
} from 'react'
import { useWindowSize } from '../../../one-v3/src/platform/windowSize'
import { HostInactiveBoundary } from '../../../one-v3/src/router/inactive'
import { SafeAreaInsetsContext } from '../../../one-v3/src/router/safeArea'
import { containerListeners } from '../ios/container-events'
import { HeaderHeightContext, HeaderShownContext } from '../ios/stack-header-contexts'
import { NativeView } from '../native/view'
import { style } from '../web/client'
import { PeachInstance } from '../web/react-client'
import { AndroidStackSheet } from './stack-sheet'
import { AndroidStackToolbar, androidToolbarHeight } from './stack-toolbar'
import type { PeachNode } from '../web/coreContract'

const mountedDisplay = style.ordinal('display', 'flex')

interface Screen {
  key: string
  name: string
  isFocused: boolean
  element: ReactNode
  options: ComponentProps<typeof AndroidStackToolbar>['options']
}

declare global {
  function __peachCall(
    op: 'configureAndroidStack',
    stack: PeachNode,
    current: PeachNode,
    previous: PeachNode | 0,
    leaving: PeachNode | 0,
    active: boolean,
  ): void
  function __peachCall(op: 'routeStatusBarHidden', hidden: boolean | undefined): void
}

export function AndroidStack({
  screens,
  focused,
  dismissTo,
}: {
  screens: Screen[]
  focused: Screen
  dismissTo(key: string, completedNatively: boolean): void
}) {
  const stack = useRef<PeachInstance>(null)
  const panels = useRef(new Map<string, PeachInstance>())
  useWindowSize()
  const safeArea =
    useContext(SafeAreaInsetsContext) ?? __peachCall('deviceMetrics').safeArea
  const previous = screens[screens.indexOf(focused) - 1]
  const sheet = focused.options.presentation === 'formSheet' && previous
  const visible = sheet ? previous : focused
  const active = focused.isFocused && !sheet && focused.options.gestureEnabled !== false
  const behind = active ? previous : undefined
  // a popped screen stays mounted until the native close transition retires it
  const [displayed, setDisplayed] = useState<{ screen: Screen; leaving?: Screen }>({
    screen: visible,
  })
  let leaving = displayed.leaving
  if (displayed.screen.key !== visible.key) {
    leaving = screens.some((screen) => screen.key === displayed.screen.key)
      ? undefined
      : displayed.screen
    setDisplayed({ screen: visible, leaving })
  }
  const currentKey = visible.key
  const previousKey = behind?.key
  const leavingKey = leaving?.key
  useLayoutEffect(() => {
    const current = panels.current.get(currentKey)
    if (stack.current && current) {
      const previous = previousKey && panels.current.get(previousKey)
      const closing = leavingKey && panels.current.get(leavingKey)
      __peachCall(
        'configureAndroidStack',
        stack.current.node,
        current.node,
        previous ? previous.node : 0,
        closing ? closing.node : 0,
        active,
      )
    }
  }, [currentKey, previousKey, leavingKey, active])
  useLayoutEffect(() => {
    const node = stack.current!.node
    containerListeners.set(node, ({ event, payload }) => {
      if (event !== 'retired') return
      setDisplayed((value) =>
        value.leaving && panels.current.get(value.leaving.key)?.node === payload.screen
          ? { screen: value.screen }
          : value,
      )
    })
    return () => {
      containerListeners.delete(node)
    }
  }, [])
  const statusBarHidden = visible.options.statusBarHidden
  useLayoutEffect(() => {
    if (statusBarHidden === undefined) return
    __peachCall('routeStatusBarHidden', statusBarHidden)
    return () => __peachCall('routeStatusBarHidden', undefined)
  }, [statusBarHidden])
  const detents = focused.options.sheetAllowedDetents
  const requested = Array.isArray(detents) ? detents[0] : undefined
  const fraction =
    typeof requested === 'number' && requested > 0 && requested <= 1 ? requested : 1
  return (
    <NativeView ref={stack} style={{ flex: 1 }}>
      {(leaving ? [...screens, leaving] : screens).map((screen, index, all) => {
        if (sheet && screen === focused) return null
        const shown = screen === visible
        const retained = shown || screen === behind || screen === leaving
        const back = screen === leaving ? undefined : all[index - 1]
        const headerShown = screen.options.headerShown === true
        const insetSides =
          screen.options.safeAreaAdjustment !== 'disabled' &&
          (safeArea.left > 0 || safeArea.right > 0)
        const toolbar = headerShown && (
          <AndroidStackToolbar
            name={screen.name}
            options={screen.options}
            onBack={back ? () => dismissTo(back.key, false) : undefined}
          />
        )
        return (
          <HostInactiveBoundary
            key={screen.key}
            hidden={!retained}
            inactive={screen.options.inactive ?? 'pause'}
          >
            <NativeView
              ref={(panel) => {
                if (panel instanceof PeachInstance) panels.current.set(screen.key, panel)
                else panels.current.delete(screen.key)
              }}
              focusInert={!screen.isFocused || screen === leaving}
              hiddenDisplay={mountedDisplay}
              pointerEvents={shown ? 'auto' : 'none'}
              importantForAccessibility={shown ? 'auto' : 'no-hide-descendants'}
              style={{
                position: 'absolute',
                top: 0,
                bottom: 0,
                left: insetSides ? safeArea.left : 0,
                right: insetSides ? safeArea.right : 0,
                opacity: retained ? 1 : 0,
              }}
            >
              {!screen.options.headerTransparent && toolbar}
              <HeaderShownContext value={headerShown}>
                <HeaderHeightContext
                  value={headerShown ? androidToolbarHeight + safeArea.top : undefined}
                >
                  <SafeAreaInsetsContext
                    value={insetSides ? { ...safeArea, left: 0, right: 0 } : safeArea}
                  >
                    {screen.element}
                  </SafeAreaInsetsContext>
                </HeaderHeightContext>
              </HeaderShownContext>
              {screen.options.headerTransparent ? toolbar : null}
            </NativeView>
          </HostInactiveBoundary>
        )
      })}
      {sheet && (
        <AndroidStackSheet
          key={focused.key}
          fraction={fraction}
          onDismiss={() => dismissTo(previous.key, true)}
        >
          {focused.element}
        </AndroidStackSheet>
      )}
    </NativeView>
  )
}
