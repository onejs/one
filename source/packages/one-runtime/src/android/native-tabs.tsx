import {
  createContext,
  forwardRef,
  use,
  useImperativeHandle,
  useLayoutEffect,
  useRef,
  useState,
  type ReactElement,
} from 'react'
import { ContainerKind, ContainerRecord } from '../ios/container-record'
import {
  NativeContainerHost as NativeContainer,
  type ContainerEvent,
} from '../ios/native-container'
import { nativeRef } from '../native/ref'
import { Box, type PeachInstance } from '../web/react-client'
import { nativeControlColor } from './display-records'
import type {
  ImageURISource,
  ViewProps,
} from '../../../one-v3/src/style/nativeStyleTypes'
import type { BarAppearanceContext } from '../ios/bar-appearance'

type ProcessedColor = ReturnType<
  React.ContextType<typeof BarAppearanceContext>['processColor']
>
type Handler = (event: { nativeEvent: ContainerEvent['payload'] }) => void
type HostEvents = 'onTabSelected' | 'onTabSelectionRejected' | 'onTabSelectionPrevented'
type ScreenEvents = 'onWillAppear' | 'onDidAppear' | 'onWillDisappear' | 'onDidDisappear'
type Host = ViewProps &
  Partial<Record<HostEvents, Handler>> & {
    navStateRequest: { selectedScreenKey: string; baseProvenance: number }
    rejectStaleNavStateUpdates?: boolean
    tabBarHidden?: boolean
    tabBarRespectsIMEInsets?: boolean
    colorScheme?: 'inherit' | 'light' | 'dark'
    background?: ProcessedColor
  }
type ItemState = {
  tabBarItemTitleFontColor?: ProcessedColor
  tabBarItemIconColor?: ProcessedColor
}
type Appearance = {
  tabBarBackgroundColor?: ProcessedColor
  tabBarItemRippleColor?: ProcessedColor
  tabBarItemLabelVisibilityMode?: 'auto' | 'selected' | 'labeled' | 'unlabeled'
  normal?: ItemState
  selected?: ItemState
  focused?: ItemState
  disabled?: ItemState
  tabBarItemIconSize?: number
  tabBarItemActiveIndicatorColor?: ProcessedColor
  tabBarItemActiveIndicatorEnabled?: boolean
  tabBarItemActiveIndicatorWidth?: number
  tabBarItemActiveIndicatorHeight?: number
  tabBarItemTitleFontFamily?: string
  tabBarItemTitleSmallLabelFontSize?: number
  tabBarItemTitleLargeLabelFontSize?: number
  tabBarItemTitleFontWeight?: string
  tabBarItemTitleFontStyle?: string
  tabBarItemBadgeBackgroundColor?: ProcessedColor
  tabBarItemBadgeTextColor?: ProcessedColor
}
type Screen = ViewProps &
  Partial<Record<ScreenEvents, Handler>> & {
    screenKey: string
    preventNativeSelection?: boolean
    title?: string | null
    badgeValue?: string
    tabBarItemTestID?: string
    tabBarItemAccessibilityLabel?: string
    specialEffects?: {
      repeatedTabSelection?: { popToRoot?: boolean; scrollToTop?: boolean }
    }
    drawableIconResourceName?: string
    imageIconResource?: ImageURISource
    selectedDrawableIconResourceName?: string
    selectedImageIconResource?: ImageURISource
    iconTinting?: 'default' | 'tinted' | 'original'
    selectedIconTinting?: 'default' | 'tinted' | 'original'
    // elements the bar draws as the item's icon, at the bar's icon size
    icon?: ReactElement
    selectedIcon?: ReactElement
    standardAppearance?: Appearance
  }
type Registered = Screen & { iconNode?: number; selectedIconNode?: number }
type Registry = { screens: Map<number, Registered>; changed(): void }

const RegistryContext = createContext<Registry | null>(null)
const SelectedScreen = createContext('')
const BarHeight = createContext(0)

const labelVisibilities: readonly NonNullable<
  Appearance['tabBarItemLabelVisibilityMode']
>[] = ['auto', 'selected', 'labeled', 'unlabeled']

// 0 keeps material's weight
function fontWeightNumber(weight: string | undefined) {
  if (weight === 'normal') return 400
  if (weight === 'bold') return 700
  return Number(weight) || 0
}

function writeAppearance(record: ContainerRecord, appearance: Appearance | undefined) {
  record
    .color(nativeControlColor(appearance?.tabBarBackgroundColor))
    .color(nativeControlColor(appearance?.tabBarItemRippleColor))
    .color(nativeControlColor(appearance?.tabBarItemActiveIndicatorColor))
    .color(nativeControlColor(appearance?.tabBarItemBadgeBackgroundColor))
    .color(nativeControlColor(appearance?.tabBarItemBadgeTextColor))
    .flag(appearance?.tabBarItemActiveIndicatorEnabled ?? true)
    .number(appearance?.tabBarItemIconSize ?? 0)
    .choice(labelVisibilities, appearance?.tabBarItemLabelVisibilityMode)
    .string(appearance?.tabBarItemTitleFontFamily)
    .number(appearance?.tabBarItemTitleSmallLabelFontSize ?? 0)
    .number(appearance?.tabBarItemTitleLargeLabelFontSize ?? 0)
    .number(fontWeightNumber(appearance?.tabBarItemTitleFontWeight))
    .flag(appearance?.tabBarItemTitleFontStyle === 'italic')
  for (const state of [
    appearance?.disabled,
    appearance?.selected,
    appearance?.focused,
    appearance?.normal,
  ])
    record
      .color(nativeControlColor(state?.tabBarItemTitleFontColor))
      .color(nativeControlColor(state?.tabBarItemIconColor))
}

export const AndroidTabsContainer = forwardRef<PeachInstance, Host>(
  function AndroidTabsContainer(props, ref) {
    const latest = useRef(props)
    const controller = useRef<{ send(spec: object): void }>(null)
    const [selected, setSelected] = useState(props.navStateRequest.selectedScreenKey)
    const [barHeight, setBarHeight] = useState(0)
    const [registry] = useState<Registry>(() => {
      const screens = new Map<number, Registered>()
      return {
        screens,
        changed() {
          const host = latest.current
          const record = new ContainerRecord(ContainerKind.androidTabs)
            .flag(false)
            .flag(host.rejectStaleNavStateUpdates)
            .flag(host.tabBarHidden)
            .flag(host.tabBarRespectsIMEInsets)
            .color(nativeControlColor(host.background))
            .string(host.navStateRequest.selectedScreenKey)
            .number(host.navStateRequest.baseProvenance)
            .count(screens.size)
          for (const [node, screen] of screens) {
            record
              .number(node)
              .string(screen.screenKey)
              .string(screen.title)
              .flag(screen.preventNativeSelection)
              .string(screen.badgeValue)
              .string(screen.tabBarItemAccessibilityLabel)
              .string(screen.tabBarItemTestID)
              .string(screen.drawableIconResourceName)
              .string(screen.imageIconResource?.uri)
              .string(screen.selectedDrawableIconResourceName)
              .string(
                screen.selectedImageIconResource
                  ? (screen.selectedImageIconResource.uri ?? '')
                  : undefined,
              )
              .string(screen.iconTinting)
              .string(screen.selectedIconTinting)
              .flag(screen.specialEffects?.repeatedTabSelection?.scrollToTop !== false)
              .number(screen.iconNode ?? 0)
              .number(screen.selectedIconNode ?? 0)
            writeAppearance(record, screen.standardAppearance)
          }
          controller.current?.send(record)
        },
      }
    })
    useLayoutEffect(() => {
      latest.current = props
      registry.changed()
    })

    function onEvent({ event, payload }: ContainerEvent) {
      if (event === 'barLayout') {
        if (typeof payload.height !== 'number')
          throw new Error('Android tab bar layout requires a height')
        setBarHeight(payload.height)
        return
      }
      const host = latest.current
      if (event === 'tabSelected' || event === 'tabSelectionRejected') {
        if (typeof payload.selectedScreenKey !== 'string')
          throw new Error('Android tabs require a selected screen key')
        setSelected(payload.selectedScreenKey)
      }
      if (event === 'tabSelected') host.onTabSelected?.({ nativeEvent: payload })
      if (event === 'tabSelectionRejected')
        host.onTabSelectionRejected?.({ nativeEvent: payload })
      if (event === 'tabSelectionPrevented')
        host.onTabSelectionPrevented?.({ nativeEvent: payload })
      if (typeof payload.node === 'string') {
        const screen = registry.screens.get(Number(payload.node))
        switch (event) {
          case 'willAppear':
            screen?.onWillAppear?.({ nativeEvent: {} })
            break
          case 'didAppear':
            screen?.onDidAppear?.({ nativeEvent: {} })
            break
          case 'willDisappear':
            screen?.onWillDisappear?.({ nativeEvent: {} })
            break
          case 'didDisappear':
            screen?.onDidDisappear?.({ nativeEvent: {} })
            break
        }
      }
    }
    return (
      <RegistryContext value={registry}>
        <SelectedScreen value={selected}>
          <BarHeight value={props.tabBarHidden ? 0 : barHeight}>
            <NativeContainer
              ref={ref}
              kind="androidTabs"
              controller={controller}
              onEvent={onEvent}
              style={props.style}
            >
              {props.children}
            </NativeContainer>
          </BarHeight>
        </SelectedScreen>
      </RegistryContext>
    )
  },
)

export const AndroidTabsScreen = forwardRef<PeachInstance, Screen>(
  function AndroidTabsScreen(props, ref) {
    const registry = use(RegistryContext)
    const selected = use(SelectedScreen)
    const barHeight = use(BarHeight)
    if (!registry) throw new Error('AndroidTabsScreen requires AndroidTabsContainer')
    const instance = useRef<PeachInstance>(null)
    const icon = useRef<PeachInstance>(null)
    const selectedIcon = useRef<PeachInstance>(null)
    useImperativeHandle(ref, () => nativeRef(instance.current!))
    useLayoutEffect(() => {
      registry.screens.set(instance.current!.node, {
        ...props,
        iconNode: icon.current?.node,
        selectedIconNode: selectedIcon.current?.node,
      })
      registry.changed()
    })
    useLayoutEffect(() => {
      const node = instance.current!.node
      return () => {
        registry.screens.delete(node)
        registry.changed()
      }
    }, [registry])
    return (
      <Box
        ref={instance}
        rnStyle={[
          props.style,
          {
            position: 'absolute',
            top: 0,
            left: 0,
            right: 0,
            bottom: barHeight,
            pointerEvents: selected === props.screenKey ? props.pointerEvents : 'none',
          },
        ]}
      >
        {(props.icon || props.selectedIcon) && (
          <Box
            rnStyle={{ position: 'absolute', width: 0, height: 0, overflow: 'hidden' }}
          >
            {[
              [icon, props.icon] as const,
              [selectedIcon, props.selectedIcon] as const,
            ].map(
              ([iconRef, element], index) =>
                element && (
                  // clipping keeps a native view for the tab bar to draw into a bitmap
                  <Box
                    key={index}
                    ref={iconRef}
                    rnStyle={{ width: 24, height: 24, overflow: 'hidden' }}
                  >
                    {element}
                  </Box>
                ),
            )}
          </Box>
        )}
        {props.children}
      </Box>
    )
  },
)
