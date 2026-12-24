import { use, type ReactNode } from 'react'
import {
  InsideContainer,
  assertOneNativeChildren,
  greedyContainer,
  markGreedyContainer,
} from './containerChildren.native'
import { dispatchSDKEvent, swiftStyleNative } from './generated/swiftStyleNative.native'
import { assertSwiftUIValue } from './generated/swiftui'
import { flattenSwiftStyle, swiftSystemVersion } from './swiftUIRuntime.native'
import type { EnvironmentProps } from './generated/containerTypes'
import type { OneNativeStyle } from './generated/controlTypes'
import type { StyleProp, ViewStyle } from 'react-native'

export { InsideContainer, assertOneNativeChildren, markGreedyContainer }

export const containers =
  'iOS.HStack, iOS.VStack, iOS.ZStack, iOS.Form, iOS.Section, iOS.GlassEffect, iOS.GroupBox, iOS.ViewThatFits, iOS.GlassEffectContainer, iOS.List, iOS.ScrollView, iOS.LazyVStack, iOS.LazyHStack, iOS.LazyVGrid, iOS.LazyHGrid, iOS.Grid, iOS.GridRow, iOS.ControlGroup, iOS.DisclosureGroup, iOS.Link, iOS.Group, iOS.Overlay, iOS.SwipeActions, iOS.NavigationStack, iOS.Toolbar, or iOS.ToolbarItem'

export function nativeEnvironmentProps({
  colorScheme,
  dynamicTypeSize,
  controlSize,
  locale,
  tint,
  isEnabled,
}: EnvironmentProps) {
  const iosVersion = swiftSystemVersion()
  if (colorScheme)
    assertSwiftUIValue('iOS.Form.colorScheme', 'ColorScheme', colorScheme, iosVersion)
  if (dynamicTypeSize)
    assertSwiftUIValue(
      'iOS.Form.dynamicTypeSize',
      'DynamicTypeSize',
      dynamicTypeSize,
      iosVersion,
    )
  if (controlSize)
    assertSwiftUIValue('iOS.Form.controlSize', 'ControlSize', controlSize, iosVersion)
  if (locale !== undefined && (typeof locale !== 'string' || !locale.trim()))
    throw new Error('iOS.Form locale must be a non-empty identifier')
  return {
    colorScheme: colorScheme ?? '',
    dynamicTypeSize: dynamicTypeSize ?? '',
    controlSize: controlSize ?? '',
    locale: locale ?? '',
    tint,
    isEnabled: isEnabled === undefined ? '' : isEnabled ? 'enabled' : 'disabled',
  }
}

export function assertNoGreedyContainer(children: ReactNode, owner: string) {
  const name = greedyContainer(children)
  if (name) throw new Error(`${name} cannot be a child of ${owner}; give it its own box`)
}

// a standalone overlay or view slot measures its content unless its style sets a
// height, so content that takes its box gets that height to fill. composed, the
// enclosing swiftui view proposes the box.
export function useAssertGreedyContentBounded(
  children: ReactNode,
  style: StyleProp<ViewStyle>,
  owner: string,
) {
  const name = greedyContainer(children)
  if (!name) return
  const height = flattenSwiftStyle(style)?.height
  if ((height == null || height === 'auto') && !use(InsideContainer))
    throw new Error(
      `${name} inside ${owner} fills the ${owner}'s box; give the ${owner} a style height`,
    )
}

// every One Native view takes swiftStyle: the converted style and the SDK events its
// modifiers raise travel with the same pair of props.
export function swiftStyleProps(swiftStyle: OneNativeStyle | undefined) {
  return {
    swiftStyle: swiftStyleNative(swiftStyle),
    onNativeSDKEvent: ({
      nativeEvent,
    }: {
      nativeEvent: { name: string; value: string }
    }) => dispatchSDKEvent(swiftStyle, nativeEvent.name, nativeEvent.value),
  }
}

// a stack takes SwiftUI's arguments: the alignment of its own alignment type and, while
// spacing is unset, the system spacing.
export function stackProps(
  name: string,
  alignments: readonly string[],
  alignment: string,
  spacing: number | undefined,
  children: ReactNode,
) {
  if (!alignments.includes(alignment))
    throw new Error(`${name} alignment must be one of ${alignments.join(', ')}`)
  if (spacing !== undefined && (!Number.isFinite(spacing) || spacing < 0))
    throw new Error(`${name} spacing must be a non-negative number`)
  assertNoGreedyContainer(children, name)
  assertOneNativeChildren(children, name)
  // a negative spacing is how the host hears it is unset
  return { alignment, spacing: spacing ?? -1 }
}
