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
import { addAndroidStackBack, androidStackPopped } from './navigation'
import { AndroidStackSheet } from './stack-sheet'
import { AndroidStackToolbar, androidToolbarHeight } from './stack-toolbar'
import type { StackAnimation } from '../../../one-v3/src/router/uikitStackTypes'
import type { PeachNode } from '../web/coreContract'

// matches PeachStack.java. unspecified and iOS-only effects use Material's shared axis
const animations: Partial<Record<StackAnimation, number>> = {
  none: 1,
  fade: 2,
  slide_from_right: 3,
  ios_from_right: 3,
  slide_from_left: 4,
  ios_from_left: 4,
  slide_from_bottom: 5,
  fade_from_bottom: 6,
}

// added to the animation of a screen that shows the one beneath it
const seeThroughAnimation = 8
const seeThrough = ({ presentation }: Screen['options']) =>
  presentation === 'transparentModal' || presentation === 'containedTransparentModal'

const mountedDisplay = style.ordinal('display', 'flex')

interface Screen {
  key: string
  name: string
  isFocused: boolean
  element: ReactNode
  options: ComponentProps<typeof AndroidStackToolbar>['options']
}

declare global {
  // true where a FragmentManager holds the stack and pops it; the hosted runtime leaves back to the page
  function __peachCall(
    op: 'configureAndroidStack',
    stack: PeachNode,
    screens: PeachNode[],
    leaving: PeachNode[],
    active: boolean,
    animations: number[],
  ): true | undefined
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
  // a stack in focus leads the system back to the stacks inside it even where it may not pop itself
  const active = focused.isFocused
  const mayPop = active && !sheet && focused.options.gestureEnabled !== false
  const behind = active && !sheet ? previous : undefined
  // a popped screen stays mounted until the native close transition retires it
  const [displayed, setDisplayed] = useState<{ screen: Screen; leaving: Screen[] }>({
    screen: visible,
    leaving: [],
  })
  let leaving = displayed.leaving
  if (displayed.screen.key !== visible.key) {
    leaving = [...leaving, displayed.screen].filter(
      ({ key }) => !screens.some((screen) => screen.key === key),
    )
    setDisplayed({ screen: visible, leaving })
  }
  const previousKey = mayPop ? previous?.key : undefined
  const [synced, resync] = useState(0)
  const held = screens.slice(0, screens.indexOf(visible) + 1)
  // the screens that show through the ones above them
  const beneath = held.slice(
    Math.max(
      0,
      held.findLastIndex(({ options }) => !seeThrough(options)),
    ),
    -1,
  )
  const stackState = JSON.stringify({
    screens: held.map(({ key, options }) => [
      key,
      (animations[options.animation ?? 'default'] ?? 0) +
        (seeThrough(options) ? seeThroughAnimation : 0),
    ]),
    leaving: leaving.map(({ key }) => key),
  })
  useLayoutEffect(() => {
    if (!stack.current) return
    const { node } = stack.current
    const state: { screens: [string, number][]; leaving: string[] } =
      JSON.parse(stackState)
    const order: PeachNode[] = []
    const moves: number[] = []
    for (const [key, animation] of state.screens) {
      const panel = panels.current.get(key)
      if (!panel) continue
      order.push(panel.node)
      moves.push(animation)
    }
    const closing = state.leaving.flatMap((key) => panels.current.get(key)?.node ?? [])
    const configure = (active: boolean) =>
      __peachCall('configureAndroidStack', node, order, closing, active, moves)
    const popsItself = configure(active)
    const removeBack =
      popsItself && previousKey ? addAndroidStackBack(previousKey) : undefined
    return () => {
      // a stack in a tab that hides gives the system back to the one that shows
      if (active) configure(false)
      removeBack?.()
    }
  }, [previousKey, active, stackState, synced])
  const dismiss = useRef(dismissTo)
  useLayoutEffect(() => {
    dismiss.current = dismissTo
  })
  useLayoutEffect(() => {
    const node = stack.current!.node
    containerListeners.set(node, ({ event, payload }) => {
      if (event === 'popped') {
        const key = (node: unknown) =>
          panels.current.entries().find(([, panel]) => panel.node === node)?.[0]
        const from = key(payload.from)
        const to = key(payload.to)
        const followed = from && to ? androidStackPopped(from, to) : false
        if (followed === undefined) dismiss.current(to!, true)
        else if (!followed) resync((count) => count + 1)
        return
      }
      if (event !== 'retired') return
      setDisplayed((value) => {
        const leaving = value.leaving.filter(
          ({ key }) => panels.current.get(key)?.node !== payload.screen,
        )
        return leaving.length < value.leaving.length ? { ...value, leaving } : value
      })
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
      {[...screens, ...leaving].map((screen, index, all) => {
        if (sheet && screen === focused) return null
        const shown = screen === visible
        const retained =
          shown ||
          screen === behind ||
          beneath.includes(screen) ||
          leaving.includes(screen)
        const back = leaving.includes(screen) ? undefined : all[index - 1]
        const headerShown = screen.options.headerShown !== false
        const insetTop = headerShown && !screen.options.headerTransparent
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
          // the panel stays while its screen pauses or unmounts, so android's stack keeps the screen
          <NativeView
            key={screen.key}
            ref={(panel) => {
              if (panel instanceof PeachInstance) panels.current.set(screen.key, panel)
              else panels.current.delete(screen.key)
            }}
            focusInert={!screen.isFocused || leaving.includes(screen)}
            pointerEvents={shown ? 'auto' : 'none'}
            importantForAccessibility={shown ? 'auto' : 'no-hide-descendants'}
            style={{
              position: 'absolute',
              top: 0,
              bottom: 0,
              left: insetSides ? safeArea.left : 0,
              right: insetSides ? safeArea.right : 0,
            }}
          >
            <HostInactiveBoundary
              hidden={!retained}
              inactive={screen.options.inactive ?? 'pause'}
            >
              <NativeView hiddenDisplay={mountedDisplay} style={{ flex: 1 }}>
                {!screen.options.headerTransparent && toolbar}
                <HeaderShownContext value={headerShown}>
                  <HeaderHeightContext
                    value={headerShown ? androidToolbarHeight + safeArea.top : undefined}
                  >
                    <SafeAreaInsetsContext
                      value={
                        insetTop || insetSides
                          ? {
                              ...safeArea,
                              ...(insetTop ? { top: 0 } : null),
                              ...(insetSides ? { left: 0, right: 0 } : null),
                            }
                          : safeArea
                      }
                    >
                      {/* the page is its own layer, so no z-index inside it covers a clear bar */}
                      <NativeView style={{ flex: 1, isolation: 'isolate' }}>
                        {screen.element}
                      </NativeView>
                    </SafeAreaInsetsContext>
                  </HeaderHeightContext>
                </HeaderShownContext>
                {screen.options.headerTransparent ? toolbar : null}
              </NativeView>
            </HostInactiveBoundary>
          </NativeView>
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
