import {
  ContainerKind,
  ContainerRecord,
  type MenuElement,
} from '@one/runtime/ios/container-record'
import { NativeContainer, type ContainerEvent } from '@one/runtime/ios/native-container'
import { NativeSafeAreaProviderHost } from '@one/runtime/ios/native-safe-area'
import {
  writeMacToolbarItems,
  type MacToolbarItem,
} from '@one/runtime/macos/toolbar-record'
import { safeAreaMetrics } from '@one/runtime/native/safe-area-observer'
import { NativeView } from '@one/runtime/native/view'
import {
  cloneElement,
  startTransition,
  useCallback,
  useImperativeHandle,
  useLayoutEffect,
  useRef,
  useState,
  type ComponentProps,
  type ContextType,
  type ReactNode,
  type Ref,
} from 'react'
import { HostInactiveBoundary } from './inactive'
import { presentationType } from './Presentations'
import { useAppRuntime } from './routeContext'
import { SafeAreaMetricsProvider, useSafeAreaFrame, useSafeAreaMetrics } from './safeArea'
import { initialWindowMetrics } from './safeAreaUI.desktop'
import { StackRouteHeader } from './stackHeader'
import {
  dispatchHeaderSearch,
  type HeaderItem,
  type HeaderSearchOptions,
  type MenuEntry,
} from './uikitStackTypes'
import type { ScreenSet } from './routeRenderContext'
import type { ScreenEntry, StackHostContext } from './Stack'
import type { PeachInstance } from '@one/runtime/web/react-client'

type StackProps = ComponentProps<NonNullable<ContextType<typeof StackHostContext>>>
type Controller = { send(spec: ContainerRecord): void }
type ToolbarActions = Map<string, () => void>

const keptScreensHostStyle = {
  position: 'relative',
  display: 'flex',
  flex: 1,
  minWidth: 0,
  minHeight: 0,
} as const

const keptScreenStyle = {
  position: 'absolute',
  top: 0,
  right: 0,
  bottom: 0,
  left: 0,
  display: 'flex',
  zIndex: 1,
} as const

export function AppKitNavigatorScreens({
  screens,
  focused,
  screenViews,
}: ScreenSet & {
  screenViews?: { current: Map<string, PeachInstance> }
}) {
  const hasNativeKept =
    screenViews !== undefined &&
    screens.some((screen) => screen.options.inactive === 'keep')
  const items = screens.map((screen) => {
    const hidden = screen !== focused
    const nativeKeep = screenViews !== undefined && screen.options.inactive === 'keep'
    if (nativeKeep) {
      return (
        <NativeView
          key={screen.key}
          ref={(view) => {
            if (view) screenViews.current.set(screen.key, view)
            else screenViews.current.delete(screen.key)
          }}
          // appkit hides the native view, but clicks are hit tested in the core, where kept
          // screens overlap and a hidden one above the focused one would take the click
          pointerEvents={hidden ? 'none' : 'auto'}
          style={keptScreenStyle}
        >
          <HostInactiveBoundary hidden={hidden} inactive={screen.options.inactive}>
            {screen.element}
          </HostInactiveBoundary>
        </NativeView>
      )
    }
    return (
      <div key={screen.key} style={{ display: hidden ? 'none' : 'flex', flex: 1 }}>
        <HostInactiveBoundary hidden={hidden} inactive={screen.options.inactive}>
          {screen.element}
        </HostInactiveBoundary>
      </div>
    )
  })
  return hasNativeKept ? <div style={keptScreensHostStyle}>{items}</div> : items
}
const routeStyle = {
  flexDirection: 'column',
  position: 'absolute',
  width: '100%',
  height: '100%',
  zIndex: 1,
}

function toolbarImage(icon: { type: string; name?: string } | undefined) {
  return icon?.type === 'sfSymbol' ? icon.name : undefined
}

function menuItems(
  entries: MenuEntry[],
  prefix: string,
  actions: ToolbarActions,
): MenuElement[] {
  return entries.flatMap((entry, index): MenuElement[] => {
    const identifier = prefix + '.' + index
    const name = toolbarImage(entry.icon)
    const base = {
      title: entry.label,
      image: name === undefined ? undefined : { type: 'symbol', name },
    } satisfies MenuElement
    if (entry.type === 'submenu')
      return [
        {
          ...base,
          displayInline: entry.inline,
          children: menuItems(entry.items, identifier, actions),
        },
      ]
    if (entry.hidden) return []
    if (!entry.disabled) actions.set(identifier, entry.onClick)
    const state =
      entry.state === 'on' || entry.state === 'mixed' ? entry.state : undefined
    return [{ ...base, identifier, disabled: entry.disabled, state }]
  })
}

export function headerItems(
  items: HeaderItem[] | undefined,
  prefix: string,
  actions: ToolbarActions,
) {
  return items?.flatMap((item, index): MacToolbarItem[] => {
    if (item.type === 'spacing') return [{ kind: 'space' }]
    if (item.type === 'picker') {
      const id = prefix + '.picker.' + item.identifier
      return [
        {
          id,
          kind: 'group',
          selectedIndex: item.selectedIndex,
          items: item.items.map(({ label, icon, disabled, onClick }, choice) => {
            const key = id + '.' + choice
            if (!disabled) actions.set(key, onClick)
            return { id: key, label, image: toolbarImage(icon), disabled }
          }),
        },
      ]
    }
    if (item.type !== 'button' && item.type !== 'menu') return []
    const id = prefix + '.' + item.type + '.' + (item.identifier ?? index)
    const props = {
      id,
      label: item.label,
      image: toolbarImage(item.icon),
      disabled: item.disabled,
      hint: item['aria-description'],
      accessibilityLabel: item['aria-label'],
      badge: item.badge?.value,
    }
    if (item.type === 'menu')
      return [
        {
          ...props,
          label: item.label || item.menu.title || item['aria-label'] || '',
          kind: 'menu',
          menu: menuItems(item.menu.items, id, actions),
        },
      ]
    if (!item.disabled) actions.set(id, item.onClick)
    return [{ ...props, kind: 'action' }]
  })
}

function MacRouteContent({
  screen,
  previous,
  active,
}: {
  screen: ScreenEntry
  previous?: ScreenEntry
  active: boolean
}) {
  const header = screen.options.header
  const content = (
    <>
      {header &&
        screen.options.headerShown !== false &&
        cloneElement(screen.element, {
          children: (
            <StackRouteHeader render={header} screen={screen} previous={previous} />
          ),
        })}
      {screen.element}
    </>
  )
  return (
    <HostInactiveBoundary hidden={!active} inactive={screen.options.inactive}>
      {content}
    </HostInactiveBoundary>
  )
}

function MacRouteArea({
  view,
  children,
}: {
  view: Ref<PeachInstance>
  children: ReactNode
}) {
  const { metrics, frameStore, update } = useSafeAreaMetrics({}, initialWindowMetrics)
  return (
    <NativeSafeAreaProviderHost
      ref={view}
      style={routeStyle}
      onNativeInsetsChange={({ nativeEvent }) => update(safeAreaMetrics(nativeEvent))}
    >
      <SafeAreaMetricsProvider metrics={metrics} frameStore={frameStore}>
        {children}
      </SafeAreaMetricsProvider>
    </NativeSafeAreaProviderHost>
  )
}

function MacStackRouteArea({
  screenKey,
  views,
  children,
}: {
  screenKey: string
  views: Map<string, PeachInstance>
  children: ReactNode
}) {
  const view = useCallback(
    (instance: PeachInstance | null) => {
      if (instance) views.set(screenKey, instance)
      else views.delete(screenKey)
    },
    [screenKey, views],
  )
  return <MacRouteArea view={view}>{children}</MacRouteArea>
}

type SearchCommand = 'focus' | 'blur' | 'setText' | 'cancel' | 'showCancel' | 'hideCancel'

function MacSearchHandle({
  search,
  send,
}: {
  search: HeaderSearchOptions
  send(command: SearchCommand, text?: string): void
}) {
  useImperativeHandle(search.ref, () => ({
    focus: () => send('focus'),
    blur: () => send('blur'),
    clearText: () => send('setText', ''),
    setText: (text) => send('setText', text),
    cancelSearch: () => send('cancel'),
    toggleCancelButton: (show) => send(show ? 'showCancel' : 'hideCancel'),
  }))
  return null
}

type MacStackProps = Pick<StackProps, 'screens' | 'dismissTo'> & {
  // a split detail column replaces its root in place, as a native split view does
  rootInPlace?: boolean
}

function MacStackCards({ screens, dismissTo, rootInPlace }: MacStackProps) {
  const controller = useRef<Controller>(null)
  const [views] = useState(() => new Map<string, PeachInstance>())
  const actions = useRef<ToolbarActions>(new Map())
  const commandSequence = useRef(0)
  const { navigation } = useAppRuntime()
  const top = screens.at(-1)!
  const [retained, setRetained] = useState<{
    source: ScreenEntry[]
    entries: ScreenEntry[]
    leaving?: string
  }>({ source: screens, entries: screens })
  if (retained.source !== screens) {
    const active = new Set(screens.map(({ key }) => key))
    const previous = retained.source.at(-1)?.key
    setRetained({
      source: screens,
      entries: [...screens, ...retained.entries.filter(({ key }) => !active.has(key))],
      leaving: previous !== top.key ? previous : retained.leaving,
    })
  }
  const canGoBack = screens.length > 1
  const options = top.options
  const search =
    options.headerShown !== false && !options.header
      ? options.headerSearchBarOptions
      : undefined

  useLayoutEffect(() => {
    const callbacks: ToolbarActions = new Map()
    const context = { canGoBack, tintColor: options.headerTintColor ?? '#007aff' }
    const headerHidden = options.headerShown === false || !!options.header
    const title =
      typeof options.headerTitle === 'string' ? options.headerTitle : options.title
    const record = new ContainerRecord(ContainerKind.macStack)
      .string(
        title ??
          (top.element.props.depth === top.element.props.chain.length - 1
            ? top.name
            : undefined),
      )
      .string(options.headerSubtitle)
      .flag(headerHidden)
      .flag(options.headerBackVisible !== false)
    writeMacToolbarItems(
      record,
      !headerHidden
        ? headerItems(options.unstable_headerLeftItems?.(context), 'left', callbacks)
        : undefined,
    )
    writeMacToolbarItems(
      record,
      !headerHidden
        ? headerItems(options.unstable_headerRightItems?.(context), 'right', callbacks)
        : undefined,
    )
    record.flag(search !== undefined)
    if (search) record.string(top.key).string(search.placeholder).flag(search.autoFocus)
    record.flag(rootInPlace).count(screens.length)
    for (const { key } of screens) record.string(key).number(views.get(key)!.node)
    record.flag(options.headerTransparent === true)
    actions.current = callbacks
    controller.current!.send(record)
  })

  const onEvent = ({ event, payload }: ContainerEvent) => {
    const { key, id, text } = payload
    if (event === 'toolbarAction' && typeof id === 'string') actions.current.get(id)?.()
    if (event === 'search') dispatchHeaderSearch(search, payload.event, text)
    if (typeof key !== 'string') return
    if (event === 'dismissed' && screens.some((screen) => screen.key === key))
      startTransition(() => dismissTo(key, false))
    else if (event === 'transitionStart' || event === 'transitionEnd') {
      const closing = payload.closing === true
      navigation.emitRouteEvent(Number(key), { type: event, data: { closing } })
      if (event === 'transitionEnd' && closing)
        setRetained((current) =>
          current.leaving === key ? { ...current, leaving: undefined } : current,
        )
    } else if (event === 'retired')
      setRetained((current) => ({
        ...current,
        entries: current.entries.filter(
          (screen) => screen.key !== key || current.source.includes(screen),
        ),
      }))
  }

  return (
    <NativeContainer
      controller={controller}
      kind="stack"
      style={{ flex: 1 }}
      onEvent={onEvent}
    >
      {search?.ref && (
        <MacSearchHandle
          search={search}
          send={(command, text) =>
            controller.current?.send(
              new ContainerRecord(ContainerKind.macSearchCommand)
                .choice(
                  ['focus', 'blur', 'setText', 'cancel', 'showCancel', 'hideCancel'],
                  command,
                )
                .string(text)
                .number(++commandSequence.current),
            )
          }
        />
      )}
      {retained.entries.map((screen, index) => (
        <MacStackRouteArea key={screen.key} screenKey={screen.key} views={views}>
          <MacRouteContent
            screen={screen}
            previous={screens[index - 1]}
            active={screen === top || screen.key === retained.leaving}
          />
        </MacStackRouteArea>
      ))}
    </NativeContainer>
  )
}

function MacStackSheet({
  screens,
  dismissTo,
  previous,
}: Pick<StackProps, 'screens' | 'dismissTo'> & { previous: ScreenEntry }) {
  const controller = useRef<Controller>(null)
  const content = useRef<PeachInstance>(null)
  const screen = screens[0]
  const frame = useSafeAreaFrame()
  const width = Math.max(1, Math.min(640, frame.width - 32))
  const height = Math.max(1, Math.min(520, frame.height - 48))
  useLayoutEffect(() => {
    controller.current!.send(
      new ContainerRecord(ContainerKind.desktopPresentation)
        .number(content.current!.node)
        .number(0)
        .flag(false)
        .flag(true)
        .flag(true)
        .number(1)
        .number(0)
        .number(width)
        .number(height),
    )
  })
  return (
    <NativeContainer
      controller={controller}
      kind="dialog"
      style={{ position: 'absolute', top: 0, left: 0, width: 0, height: 0, zIndex: 2 }}
      onEvent={({ event }) => {
        if (event !== 'shouldDismiss' || screen.options.gestureEnabled === false)
          return false
        startTransition(() => dismissTo(previous.key, false))
        return false
      }}
    >
      <MacRouteArea view={content}>
        <MacStackSurface screens={screens} dismissTo={dismissTo} />
      </MacRouteArea>
    </NativeContainer>
  )
}

function MacStackSurface({ screens, dismissTo, rootInPlace }: MacStackProps) {
  const sheetAt = screens.findIndex(
    ({ options }, index) =>
      index > 0 && presentationType(options.presentation) !== undefined,
  )
  return (
    <>
      <MacStackCards
        screens={sheetAt < 0 ? screens : screens.slice(0, sheetAt)}
        dismissTo={dismissTo}
        rootInPlace={rootInPlace}
      />
      {sheetAt >= 0 && (
        <MacStackSheet
          key={screens[sheetAt].key}
          screens={screens.slice(sheetAt)}
          previous={screens[sheetAt - 1]}
          dismissTo={dismissTo}
        />
      )}
    </>
  )
}

export function AppKitStackHost({
  screens,
  dismissTo,
  rootInPlace,
}: StackProps & Pick<MacStackProps, 'rootInPlace'>) {
  return (
    <MacStackSurface screens={screens} dismissTo={dismissTo} rootInPlace={rootInPlace} />
  )
}
