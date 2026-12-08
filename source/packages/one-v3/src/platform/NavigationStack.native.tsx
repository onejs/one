import {
  Children,
  isValidElement,
  useMemo,
  type ReactElement,
  type ReactNode,
} from 'react'
import {
  InsideContainer,
  assertOneNativeChildren,
  isElementOf,
} from './containerChildren.native'
import { dispatchSDKEvent, swiftStyleNative } from './generated/swiftStyleNative.native'
import { assertSwiftUIValue } from './generated/swiftui'
import NativeContent from './specs/OneNativeNavigationStackContentNativeComponent.native'
import NativeNavigationStack from './specs/OneNativeNavigationStackNativeComponent.native'
import NativeToolbarDefaultItem from './specs/OneNativeToolbarDefaultItemNativeComponent.native'
import NativeToolbarItemGroup from './specs/OneNativeToolbarItemGroupNativeComponent.native'
import NativeToolbarItem from './specs/OneNativeToolbarItemNativeComponent.native'
import NativeToolbar from './specs/OneNativeToolbarNativeComponent.native'
import NativeToolbarSpacer from './specs/OneNativeToolbarSpacerNativeComponent.native'
import { swiftSystemVersion } from './swiftUIRuntime.native'
import { viewportStyle } from './viewportStyle.native'
import type {
  NavigationStackProps,
  ToolbarItemGroupProps,
  ToolbarItemProps,
  ToolbarProps,
  ToolbarContentProps,
  ToolbarSpacerProps,
  DefaultToolbarItemProps,
} from './generated/containerTypes'

// the root content is a Fabric child of the stack that hosts the React Native subtree in
// the box SwiftUI proposes, so its descendants are laid out by that box and not by Yoga.
const CONTENT_STYLE = { position: 'absolute', left: 0, top: 0 } as const

const TOOLBAR_CHILDREN =
  'Swift.ToolbarItem, Swift.ToolbarItemGroup, Swift.ToolbarSpacer, and Swift.DefaultToolbarItem'

// the three markers are read by Swift.Toolbar and Swift.NavigationStack and never render
// where they are written, exactly like Swift.Tab inside Swift.TabView.
function ToolbarMarker(_props: ToolbarProps): never {
  throw new Error(
    'Swift.Toolbar must be a direct child of Swift.NavigationStack or Swift.TabView, or a NavigationSplitView column',
  )
}

export function ToolbarContent(_props: ToolbarContentProps): never {
  throw new Error('Swift.Toolbar.Content must be a direct child of Swift.Toolbar')
}

export const Toolbar = Object.assign(ToolbarMarker, { Content: ToolbarContent })

export function ToolbarItem(_props: ToolbarItemProps): never {
  throw new Error('Swift.ToolbarItem must be a direct child of Swift.Toolbar')
}

export function ToolbarItemGroup(_props: ToolbarItemGroupProps): never {
  throw new Error('Swift.ToolbarItemGroup must be a direct child of Swift.Toolbar')
}

export function ToolbarSpacer(_props: ToolbarSpacerProps): never {
  throw new Error('Swift.ToolbarSpacer must be a direct child of Swift.Toolbar')
}

export function DefaultToolbarItem(_props: DefaultToolbarItemProps): never {
  throw new Error('Swift.DefaultToolbarItem must be a direct child of Swift.Toolbar')
}

// every placement the SDK declares is accepted, and one it does not is rejected before a
// native prop carries it.
function toolbarPlacement(value: string | undefined, owner: string, iosVersion: number) {
  const placement = value ?? 'automatic'
  if (typeof placement !== 'string')
    throw new Error(`${owner} placement must be a string`)
  assertSwiftUIValue(`${owner}.placement`, 'ToolbarItemPlacement', placement, iosVersion)
  return placement
}

function ToolbarItemNode({
  element,
  iosVersion,
}: {
  element: ReactElement<ToolbarItemProps>
  iosVersion: number
}) {
  const props = element.props
  if (Children.count(props.children) === 0)
    throw new Error('Swift.ToolbarItem needs children')
  assertOneNativeChildren(props.children, 'Swift.ToolbarItem')
  return (
    <NativeToolbarItem
      {...props}
      placement={toolbarPlacement(props.placement, 'Swift.ToolbarItem', iosVersion)}
      swiftStyle={swiftStyleNative(props.swiftStyle)}
      onNativeSDKEvent={({ nativeEvent }) =>
        dispatchSDKEvent(props.swiftStyle, nativeEvent.name, nativeEvent.value)
      }
    >
      <InsideContainer value={true}>{props.children}</InsideContainer>
    </NativeToolbarItem>
  )
}

function ToolbarItemGroupNode({
  element,
  iosVersion,
}: {
  element: ReactElement<ToolbarItemGroupProps>
  iosVersion: number
}) {
  const props = element.props
  if (Children.count(props.children) === 0)
    throw new Error('Swift.ToolbarItemGroup needs children')
  assertOneNativeChildren(props.children, 'Swift.ToolbarItemGroup')
  if (props.systemImage !== undefined && !props.label)
    throw new Error('Swift.ToolbarItemGroup systemImage requires a label')
  return (
    <NativeToolbarItemGroup
      {...props}
      label={props.label ?? ''}
      systemImage={props.systemImage ?? ''}
      placement={toolbarPlacement(props.placement, 'Swift.ToolbarItemGroup', iosVersion)}
      swiftStyle={swiftStyleNative(props.swiftStyle)}
      onNativeSDKEvent={({ nativeEvent }) =>
        dispatchSDKEvent(props.swiftStyle, nativeEvent.name, nativeEvent.value)
      }
    >
      <InsideContainer value={true}>{props.children}</InsideContainer>
    </NativeToolbarItemGroup>
  )
}

function ToolbarSpacerNode({
  element,
  iosVersion,
}: {
  element: ReactElement<ToolbarSpacerProps>
  iosVersion: number
}) {
  const props = element.props
  if (Children.count(props.children) !== 0)
    throw new Error('Swift.ToolbarSpacer takes no children')
  if (iosVersion < 26) throw new Error('Swift.ToolbarSpacer requires iOS 26 or later')
  const sizing = props.sizing ?? 'flexible'
  assertSwiftUIValue('iOS.ToolbarSpacer.sizing', 'SpacerSizing', sizing, iosVersion)
  return (
    <NativeToolbarSpacer
      {...props}
      sizing={sizing}
      placement={toolbarPlacement(props.placement, 'Swift.ToolbarSpacer', iosVersion)}
    />
  )
}

function DefaultToolbarItemNode({
  element,
  iosVersion,
}: {
  element: ReactElement<DefaultToolbarItemProps>
  iosVersion: number
}) {
  const props = element.props
  if (Children.count(props.children) !== 0)
    throw new Error('Swift.DefaultToolbarItem takes no children')
  if (iosVersion < 26)
    throw new Error('Swift.DefaultToolbarItem requires iOS 26 or later')
  assertSwiftUIValue(
    'iOS.DefaultToolbarItem.kind',
    'ToolbarDefaultItemKind',
    props.kind,
    iosVersion,
  )
  return (
    <NativeToolbarDefaultItem
      {...props}
      placement={toolbarPlacement(
        props.placement,
        'Swift.DefaultToolbarItem',
        iosVersion,
      )}
    />
  )
}

// one Swift.Toolbar becomes one native toolbar: its markers read as toolbar entries in
// the order they are written, and the stack merges every toolbar it is given.
export function ToolbarNode({
  children,
  iosVersion,
}: {
  children: ReactNode
  iosVersion: number
}) {
  let contentCount = 0
  const toolbarItems: ReactNode[] = []
  for (const child of Children.toArray(children)) {
    if (!isElementOf(child, ToolbarContent)) {
      toolbarItems.push(child)
      continue
    }
    contentCount += 1
    if (contentCount > 1)
      throw new Error('Swift.Toolbar accepts one Swift.Toolbar.Content')
    const content = child.props.children
    if (Children.count(content) === 0)
      throw new Error('Swift.Toolbar.Content needs children')
    toolbarItems.push(...Children.toArray(content))
  }
  const items = toolbarItems.map((child, index) => {
    if (!isValidElement(child))
      throw new Error(`Swift.Toolbar children must be elements: ${TOOLBAR_CHILDREN}`)
    const key = `${index}`
    if (isElementOf(child, ToolbarItem))
      return <ToolbarItemNode key={key} element={child} iosVersion={iosVersion} />
    if (isElementOf(child, ToolbarItemGroup))
      return <ToolbarItemGroupNode key={key} element={child} iosVersion={iosVersion} />
    if (isElementOf(child, ToolbarSpacer))
      return <ToolbarSpacerNode key={key} element={child} iosVersion={iosVersion} />
    if (isElementOf(child, DefaultToolbarItem))
      return <DefaultToolbarItemNode key={key} element={child} iosVersion={iosVersion} />
    throw new Error(`Swift.Toolbar accepts ${TOOLBAR_CHILDREN} elements as children`)
  })
  return <NativeToolbar>{items}</NativeToolbar>
}

// a real SwiftUI NavigationStack whose root is the React Native content beside it, with
// the navigation bar filled by Swift.Toolbar. navigationTitle,
// navigationBarTitleDisplayMode, and every other scalar navigation or toolbar modifier
// reach the stack through swiftStyle, so nothing about the bar is a bespoke prop.
export function NavigationStack({
  children,
  swiftStyle,
  style,
  ...props
}: NavigationStackProps) {
  const iosVersion = swiftSystemVersion()
  const { toolbars, content } = useMemo(() => {
    const toolbars: ReactElement<ToolbarProps>[] = []
    const content: ReactNode[] = []
    for (const child of Children.toArray(children)) {
      if (child === null || child === undefined || typeof child === 'boolean') continue
      if (isElementOf(child, Toolbar)) {
        toolbars.push(child)
        continue
      }
      if (isValidElement(child)) {
        if (
          child.type === ToolbarItem ||
          child.type === ToolbarItemGroup ||
          child.type === ToolbarSpacer ||
          child.type === DefaultToolbarItem
        )
          throw new Error(
            `Swift.NavigationStack accepts Swift.Toolbar elements or React Native content as children; ${TOOLBAR_CHILDREN} belong inside Swift.Toolbar`,
          )
      }
      content.push(child)
    }
    return { toolbars, content }
  }, [children])

  return (
    <NativeNavigationStack
      {...props}
      style={viewportStyle(style)}
      swiftStyle={swiftStyleNative(swiftStyle)}
      onNativeSDKEvent={({ nativeEvent }) =>
        dispatchSDKEvent(swiftStyle, nativeEvent.name, nativeEvent.value)
      }
    >
      {toolbars.map((toolbar, index) => (
        <ToolbarNode key={index} iosVersion={iosVersion}>
          {toolbar.props.children}
        </ToolbarNode>
      ))}
      <NativeContent collapsable={false} style={CONTENT_STYLE}>
        <InsideContainer value={false}>{content}</InsideContainer>
      </NativeContent>
    </NativeNavigationStack>
  )
}
