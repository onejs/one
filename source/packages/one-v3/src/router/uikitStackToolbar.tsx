import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import {
  NativeMenuAction,
  NativeToolbarHost,
  NativeToolbarItem,
} from '@one/runtime/ios/native-toolbar'
import { Children, isValidElement, type ReactNode } from 'react'
import {
  resolveToolbarParts,
  StackToolbar,
  StackToolbarHostContext,
} from './stackToolbar'
import type {
  BottomToolbarHostProps,
  StackToolbarButtonProps as ButtonProps,
  StackToolbarMenuActionProps as ActionProps,
  StackToolbarMenuProps as MenuProps,
  StackToolbarSearchBarSlotProps as SearchBarSlotProps,
  StackToolbarSpacerProps as SpacerProps,
} from './stackToolbar'

function nativeIcon(icon: ReturnType<typeof resolveToolbarParts>['icon']) {
  if (!icon) return {}
  if ('sf' in icon) return { systemImageName: icon.sf }
  const imageRenderingMode = icon.renderingMode
  return 'xcasset' in icon
    ? { xcassetName: icon.xcasset, imageRenderingMode }
    : { imageSource: icon.src, imageRenderingMode }
}

function bottomMenu(props: MenuProps, key: string, nested: boolean): ReactNode {
  if (props.hidden) return null
  const { label, icon } = resolveToolbarParts(props)
  const { systemImageName, ...image } = nativeIcon(icon)
  const children = Children.toArray(props.children).flatMap<ReactNode>((child, index) => {
    const identifier = key + '-' + index
    if (isValidElement<MenuProps>(child) && child.type === StackToolbar.Menu)
      return [bottomMenu(child.props, identifier, true)]
    if (!isValidElement<ActionProps>(child) || child.type !== StackToolbar.MenuAction)
      return []
    const { label, icon } = resolveToolbarParts(child.props)
    const { systemImageName, ...image } = nativeIcon(icon)
    return [
      <NativeMenuAction
        key={identifier}
        identifier={identifier}
        title={label}
        {...image}
        icon={systemImageName}
        disabled={child.props.disabled}
        destructive={child.props.destructive}
        hidden={child.props.hidden}
        isOn={child.props.isOn}
        keepPresented={child.props.unstable_keepPresented}
        subtitle={child.props.subtitle}
        discoverabilityLabel={child.props.discoverabilityLabel}
        accessibilityLabel={child.props['aria-label']}
        accessibilityHint={child.props['aria-description']}
        onSelected={child.props.onClick}
      />,
    ]
  })
  if (!children.some(Boolean)) return null
  return (
    <NativeMenuAction
      key={key}
      identifier={props.identifier ?? key}
      title={props.title ?? (nested ? label : '')}
      label={nested ? undefined : label}
      {...image}
      icon={systemImageName}
      disabled={props.disabled}
      destructive={props.destructive}
      tintColor={props.tintColor}
      barButtonItemStyle={props.variant}
      titleStyle={flattenStyleObject(props.style)}
      sharesBackground={!props.separateBackground}
      hidesSharedBackground={props.hidesSharedBackground}
      displayAsPalette={props.palette}
      displayInline={props.inline}
      preferredElementSize={props.elementSize}
      accessibilityLabel={props['aria-label']}
      accessibilityHint={props['aria-description']}
    >
      {children}
    </NativeMenuAction>
  )
}

function BottomToolbar({ children }: BottomToolbarHostProps) {
  const items = Children.toArray(children).flatMap((child, index): ReactNode[] => {
    const identifier = 'stack-toolbar-' + index
    if (isValidElement<ButtonProps>(child) && child.type === StackToolbar.Button) {
      const props = child.props
      const { label, icon, badge } = resolveToolbarParts(props)
      return [
        <NativeToolbarItem
          key={identifier}
          identifier={props.identifier ?? identifier}
          title={label}
          {...nativeIcon(icon)}
          tintColor={props.tintColor}
          barButtonItemStyle={props.variant}
          titleStyle={flattenStyleObject(props.style)}
          sharesBackground={!props.separateBackground}
          hidesSharedBackground={props.hidesSharedBackground}
          disabled={props.disabled}
          hidden={props.hidden}
          selected={props.selected}
          badgeConfiguration={
            badge && { ...flattenStyleObject(badge.style), value: badge.children }
          }
          accessibilityLabel={props['aria-label']}
          accessibilityHint={props['aria-description']}
          onSelected={props.onClick}
        />,
      ]
    }
    if (isValidElement<MenuProps>(child) && child.type === StackToolbar.Menu)
      return [bottomMenu(child.props, identifier, false)]
    if (isValidElement<SpacerProps>(child) && child.type === StackToolbar.Spacer)
      return [
        <NativeToolbarItem
          key={identifier}
          identifier={identifier}
          {...child.props}
          type={child.props.width === undefined ? 'fluidSpacer' : 'fixedSpacer'}
        />,
      ]
    if (
      isValidElement<SearchBarSlotProps>(child) &&
      child.type === StackToolbar.SearchBarSlot
    )
      return [
        <NativeToolbarItem
          key={identifier}
          identifier={identifier}
          type="searchBar"
          sharesBackground={!child.props.separateBackground}
          hidesSharedBackground={child.props.hidesSharedBackground}
          hidden={child.props.hidden}
        />,
      ]
    return []
  })
  return items.some(Boolean) ? (
    <NativeToolbarHost
      style={{
        position: 'absolute',
        top: 0,
        left: 0,
        width: 1,
        height: 1,
        backgroundColor: 'transparent',
      }}
    >
      {items}
    </NativeToolbarHost>
  ) : null
}

export function UIKitStackToolbarHost({ children }: { children: ReactNode }) {
  return (
    <StackToolbarHostContext value={BottomToolbar}>{children}</StackToolbarHostContext>
  )
}
