import { forwardRef, useContext, useLayoutEffect, useRef } from 'react'
import { BarAppearanceContext, barImageSource } from './bar-appearance'
import {
  ContainerKind,
  ContainerRecord,
  type BarBadge,
  type BarImage,
  type BarTextStyle,
} from './container-record'
import { NativeContainer, type ContainerEvent } from './native-container'
import type { BarImageSource } from '../../../one-v3/src/router/uikitStackTypes'
import type { ViewProps } from '../../../one-v3/src/style/nativeStyleTypes'
import type { PeachInstance } from '../web/react-client'

type Props = ViewProps & {
  identifier?: string
  title?: string
  label?: string
  subtitle?: string
  discoverabilityLabel?: string
  accessibilityLabel?: string
  accessibilityHint?: string
  icon?: string
  systemImageName?: string
  xcassetName?: string
  imageSource?: BarImageSource
  imageRenderingMode?: 'template' | 'original'
  type?: (typeof TYPES)[number]
  barButtonItemStyle?: (typeof STYLES)[number]
  hidden?: boolean
  disabled?: boolean
  selected?: boolean
  destructive?: boolean
  keepPresented?: boolean
  isOn?: boolean
  displayInline?: boolean
  displayAsPalette?: boolean
  singleSelection?: boolean
  hidesSharedBackground?: boolean
  sharesBackground?: boolean
  animated?: boolean
  preferredElementSize?: 'auto' | 'small' | 'medium' | 'large'
  width?: number
  tintColor?: unknown
  badgeConfiguration?: BarBadge
  titleStyle?: BarTextStyle
  onSelected?: unknown
}

const TYPES = ['normal', 'fixedSpacer', 'fluidSpacer', 'searchBar'] as const
const STYLES = ['plain', 'done', 'prominent'] as const
const SIZES = ['auto', 'small', 'medium', 'large'] as const

// One's toolbar host, item and menu action view managers (OneToolbarHost, OneToolbarItem,
// OneMenuAction): props cross as the container spec, onSelected comes back as an event
function toolbarContainer(kind: 'toolbar' | 'toolbarItem' | 'menuAction') {
  return forwardRef<PeachInstance, Props>(function ToolbarContainer(props, ref) {
    const controller = useRef<{ send(record: ContainerRecord): void }>(null)
    const { children, style } = props
    const { processColor, resolveImage } = useContext(BarAppearanceContext)
    useLayoutEffect(() => {
      const renderingMode = props.imageRenderingMode ?? 'original'
      const source = barImageSource(props.imageSource, resolveImage, renderingMode)
      // a symbol, else the asset, else the remote image
      const image = (symbol: string | undefined): BarImage | undefined =>
        symbol
          ? { type: 'symbol', name: symbol }
          : props.xcassetName
            ? { type: 'xcasset', name: props.xcassetName, renderingMode }
            : source
      const badge = props.badgeConfiguration
      const titleStyle = props.titleStyle
      // native/core/containers/toolbar_record.h reads these in this order
      const out = new ContainerRecord(ContainerKind.toolbarEntry)
        .string(props.identifier)
        .string(props.title)
        .string(props.label)
        .string(props.subtitle)
        .string(props.discoverabilityLabel)
        .string(props.accessibilityLabel)
        .string(props.accessibilityHint)
        .choice(TYPES, props.type)
        .choice(STYLES, props.barButtonItemStyle)
        .flag(props.hidden)
        .flag(props.disabled)
        .flag(props.selected)
        .flag(props.destructive)
        .flag(props.keepPresented)
        .flag(props.isOn)
        .flag(props.displayInline)
        .flag(props.displayAsPalette)
        .flag(props.singleSelection)
        .flag(props.hidesSharedBackground)
        .optionalFlag(props.sharesBackground)
        .optionalFlag(props.animated)
        .choice(SIZES, props.preferredElementSize)
        .optionalNumber(props.width)
        .color(processColor(props.tintColor))
        .barImage(image(props.icon))
        .barImage(image(props.systemImageName))
        .barBadge(
          badge && {
            ...badge,
            backgroundColor: processColor(badge.backgroundColor),
            color: processColor(badge.color),
          },
        )
        .barTextStyle(
          titleStyle && { ...titleStyle, color: processColor(titleStyle.color) },
        )
      controller.current!.send(out)
    })
    const onEvent = ({ event }: ContainerEvent) => {
      if (event !== 'selected') throw new Error('invalid toolbar event: ' + event)
      const listener = props.onSelected
      if (typeof listener === 'function') listener({ nativeEvent: {} })
    }
    return (
      <NativeContainer
        ref={ref}
        controller={controller}
        kind={kind}
        style={style}
        onEvent={onEvent}
      >
        {children}
      </NativeContainer>
    )
  })
}

export const NativeToolbarHost = toolbarContainer('toolbar')
export const NativeToolbarItem = toolbarContainer('toolbarItem')
export const NativeMenuAction = toolbarContainer('menuAction')
