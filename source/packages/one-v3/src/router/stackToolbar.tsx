import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import {
  Children,
  createContext,
  isValidElement,
  useContext,
  useLayoutEffect,
  useMemo,
  type ComponentType,
  type ReactNode,
} from 'react'
import { useNavigation } from './hooks'
import type { MenuActionProps } from '../platform/menu/types'
import type { ToolbarHostProps, ToolbarItemProps } from '../platform/toolbar/types'
import type { ColorValue, StyleProp, TextStyle } from '../style/nativeStyleTypes'
import type { ScreenOptions } from './Stack'
import type { BarImageSource } from './uikitStackTypes'
import type { HeaderBadge, HeaderItem, MenuEntry } from './uikitStackTypes'

export const StackToolbarHostContext =
  /* @__PURE__ */ createContext<ComponentType<BottomToolbarHostProps> | null>(null)

export type StackToolbarPlacement = 'left' | 'right' | 'bottom'
export type StackToolbarVariant = NonNullable<ToolbarItemProps['barButtonItemStyle']>
export type StackToolbarLabelProps = { children?: string }

export type StackToolbarProps = {
  placement?: StackToolbarPlacement
  asChild?: boolean
  children?: ReactNode
}

type IconProps =
  | { sf: string }
  | { xcasset: string; renderingMode?: 'template' | 'original' }
  | { src: BarImageSource; renderingMode?: 'template' | 'original' }

type BadgeProps = {
  children?: string
  style?: StyleProp<
    Pick<
      TextStyle,
      'color' | 'backgroundColor' | 'fontFamily' | 'fontSize' | 'fontWeight'
    >
  >
}

type ActionProps = Pick<
  MenuActionProps,
  'disabled' | 'destructive' | 'hidden' | 'isOn' | 'discoverabilityLabel' | 'subtitle'
> & {
  'aria-label'?: string
  'aria-description'?: string
  children?: ReactNode
  image?: BarImageSource
  icon?: BarImageSource
  iconRenderingMode?: 'template' | 'original'
  unstable_keepPresented?: boolean
  onClick?: () => void
}

type ItemProps = Omit<
  ActionProps,
  'unstable_keepPresented' | 'isOn' | 'discoverabilityLabel' | 'subtitle'
> &
  Pick<ToolbarItemProps, 'hidesSharedBackground'> & {
    tintColor?: ColorValue
    variant?: StackToolbarVariant
    identifier?: string
    separateBackground?: boolean
    style?: StyleProp<TextStyle>
  }
type PickerValue = string | number
type PickerProps<Value extends PickerValue> = {
  value: Value
  onValueChange(value: Value): void
  children?: ReactNode
}
type ButtonProps = ItemProps &
  Pick<ToolbarItemProps, 'selected'> & { value?: PickerValue }
type MenuProps = Omit<ItemProps, 'onClick'> & {
  title?: string
  inline?: boolean
  palette?: boolean
  elementSize?: MenuActionProps['preferredElementSize']
}
type SpacerProps = Pick<ToolbarItemProps, 'width' | 'hidden' | 'sharesBackground'>
type SearchBarSlotProps = Pick<
  ItemProps,
  'hidden' | 'hidesSharedBackground' | 'separateBackground'
>

function Picker<Value extends PickerValue>(_props: PickerProps<Value>) {
  return null
}

function Button(_props: ButtonProps) {
  return null
}
function Menu(_props: MenuProps) {
  return null
}
function MenuItem(_props: ActionProps) {
  return null
}
function Label(_props: StackToolbarLabelProps) {
  return null
}
function Icon(_props: IconProps) {
  return null
}
function Badge(_props: BadgeProps) {
  return null
}
function Spacer(_props: SpacerProps) {
  return null
}
function SearchBarSlot(_props: SearchBarSlotProps) {
  return null
}

export function resolveToolbarParts({
  children,
  icon,
  image,
  iconRenderingMode,
}: ActionProps) {
  let label: string | undefined
  let iconChild: IconProps | undefined
  let badge: BadgeProps | undefined
  const text: (string | number)[] = []
  Children.forEach(children, (child) => {
    if (typeof child === 'string' || typeof child === 'number') text.push(child)
    else if (isValidElement<{ children?: string }>(child) && child.type === Label)
      label ??= child.props.children
    else if (isValidElement<IconProps>(child) && child.type === Icon)
      iconChild ??= child.props
    else if (isValidElement<BadgeProps>(child) && child.type === Badge)
      badge ??= child.props
  })
  const source = image ?? (typeof icon === 'string' ? undefined : icon)
  const resolvedIcon =
    iconChild ??
    (typeof icon === 'string'
      ? { sf: icon }
      : source && { src: source, renderingMode: iconRenderingMode })
  return { label: label ?? text.join(''), icon: resolvedIcon, badge }
}

function headerIcon(icon: ReturnType<typeof resolveToolbarParts>['icon']) {
  if (!icon) return undefined
  if ('sf' in icon) return { type: 'sfSymbol', name: icon.sf }
  if ('xcasset' in icon)
    return { type: 'xcasset', name: icon.xcasset, renderingMode: icon.renderingMode }
  return { type: 'image', source: icon.src, renderingMode: icon.renderingMode }
}

function headerMenuEntries(children: ReactNode): MenuEntry[] {
  return Children.toArray(children).flatMap((child): MenuEntry[] => {
    if (isValidElement<MenuProps>(child) && child.type === Menu && !child.props.hidden) {
      const { label, icon } = resolveToolbarParts(child.props)
      return [
        {
          type: 'submenu',
          label: child.props.title ?? label,
          icon: headerIcon(icon),
          destructive: child.props.destructive,
          inline: child.props.inline,
          layout: child.props.palette ? 'palette' : undefined,
          items: headerMenuEntries(child.props.children),
        },
      ]
    }
    if (!isValidElement<ActionProps>(child) || child.type !== MenuItem) return []
    const { label, icon } = resolveToolbarParts(child.props)
    return [
      {
        type: 'action',
        label,
        icon: headerIcon(icon),
        onClick: () => child.props.onClick?.(),
        state: child.props.isOn ? 'on' : undefined,
        disabled: child.props.disabled,
        destructive: child.props.destructive,
        hidden: child.props.hidden,
        keepsMenuPresented: child.props.unstable_keepPresented,
        discoverabilityLabel: child.props.discoverabilityLabel,
        description: child.props.subtitle,
      },
    ]
  })
}

export function stackToolbarOptions({
  placement,
  asChild,
  children,
}: StackToolbarProps): ScreenOptions {
  if (placement !== 'left' && placement !== 'right') return {}
  const custom = asChild ? () => children : undefined
  const items = asChild
    ? undefined
    : () =>
        Children.toArray(children).flatMap((child, index): HeaderItem[] => {
          if (isValidElement<PickerProps<PickerValue>>(child) && child.type === Picker) {
            const { value, onValueChange, children: choices } = child.props
            const buttons = Children.toArray(choices).filter(
              (
                choice,
              ): choice is React.ReactElement<ButtonProps & { value: PickerValue }> =>
                isValidElement<ButtonProps>(choice) &&
                choice.type === Button &&
                choice.props.value !== undefined &&
                !choice.props.hidden,
            )
            return buttons.length
              ? [
                  {
                    type: 'picker',
                    identifier: 'stack-toolbar-' + index,
                    selectedIndex: buttons.findIndex(
                      (button) => button.props.value === value,
                    ),
                    items: buttons.map(({ props }) => {
                      const { label, icon } = resolveToolbarParts(props)
                      return {
                        label,
                        icon: headerIcon(icon),
                        disabled: props.disabled,
                        onClick: () => {
                          if (props.value !== value) onValueChange(props.value)
                        },
                      }
                    }),
                  },
                ]
              : []
          }
          if (isValidElement<SpacerProps>(child) && child.type === Spacer)
            return !child.props.hidden && child.props.width !== undefined
              ? [{ type: 'spacing', spacing: child.props.width }]
              : []
          if (
            !isValidElement<ButtonProps & MenuProps>(child) ||
            (child.type !== Button && child.type !== Menu) ||
            child.props.hidden
          )
            return []
          const { label, icon, badge } = resolveToolbarParts(child.props)
          const headerBadge: HeaderBadge | undefined =
            badge?.children === undefined
              ? undefined
              : {
                  value: badge.children,
                  style: flattenStyleObject(badge.style),
                }
          const common = {
            label,
            icon: headerIcon(icon),
            identifier: child.props.identifier ?? 'stack-toolbar-' + index,
            disabled: child.props.disabled,
            variant: child.props.variant,
            tintColor: child.props.tintColor,
            sharesBackground: !child.props.separateBackground,
            hidesSharedBackground: child.props.hidesSharedBackground,
            'aria-label': child.props['aria-label'],
            'aria-description': child.props['aria-description'],
            badge: headerBadge,
            labelStyle: child.props.style,
          }
          return child.type === Menu
            ? [
                {
                  ...common,
                  type: 'menu',
                  menu: {
                    title: child.props.title,
                    layout: child.props.palette ? 'palette' : undefined,
                    items: headerMenuEntries(child.props.children),
                  },
                },
              ]
            : [
                {
                  ...common,
                  type: 'button',
                  selected: child.props.selected,
                  onClick: () => child.props.onClick?.(),
                },
              ]
        })
  return placement === 'left'
    ? { headerLeft: custom, unstable_headerLeftItems: items }
    : { headerRight: custom, unstable_headerRightItems: items }
}

function HeaderToolbar({ placement, asChild, children }: StackToolbarProps) {
  const navigation = useNavigation()
  const options = useMemo(
    () => stackToolbarOptions({ placement, asChild, children }),
    [placement, asChild, children],
  )
  useLayoutEffect(() => navigation.setOptions(options), [navigation, options])
  return null
}

function Toolbar(props: StackToolbarProps) {
  const BottomToolbar = useContext(StackToolbarHostContext)
  if (props.placement === 'left' || props.placement === 'right') {
    return <HeaderToolbar {...props} />
  }
  return BottomToolbar ? <BottomToolbar>{props.children}</BottomToolbar> : null
}

export const StackToolbar = /* @__PURE__ */ Object.assign(Toolbar, {
  Picker,
  Button,
  Menu,
  MenuAction: MenuItem,
  Label,
  Icon,
  Badge,
  Spacer,
  SearchBarSlot,
})

export type {
  BadgeProps as StackToolbarBadgeProps,
  ButtonProps as StackToolbarButtonProps,
  IconProps as StackToolbarIconProps,
  ActionProps as StackToolbarMenuActionProps,
  MenuProps as StackToolbarMenuProps,
  SearchBarSlotProps as StackToolbarSearchBarSlotProps,
  SpacerProps as StackToolbarSpacerProps,
}

export type BottomToolbarHostProps = ToolbarHostProps

type BottomToolbarItemData = Pick<
  ToolbarItemProps,
  | 'identifier'
  | 'title'
  | 'systemImageName'
  | 'xcassetName'
  | 'image'
  | 'imageRenderingMode'
  | 'tintColor'
  | 'barButtonItemStyle'
  | 'hidesSharedBackground'
  | 'hidden'
  | 'disabled'
  | 'accessibilityLabel'
  | 'accessibilityHint'
> & { sharesBackground: boolean }

export type BottomToolbarButtonData = BottomToolbarItemData &
  Pick<ToolbarItemProps, 'selected' | 'titleStyle'> & {
    kind: 'button'
    badgeConfiguration?: NonNullable<ToolbarItemProps['badgeConfiguration']> & {
      value: string
    }
    handler: () => void
  }

type BottomToolbarMenuEntry = Pick<
  MenuActionProps,
  | 'identifier'
  | 'icon'
  | 'xcassetName'
  | 'image'
  | 'imageRenderingMode'
  | 'destructive'
  | 'hidden'
  | 'accessibilityLabel'
  | 'accessibilityHint'
> & { title: string }

export type BottomToolbarMenuActionData = BottomToolbarMenuEntry &
  Pick<
    MenuActionProps,
    'disabled' | 'isOn' | 'keepPresented' | 'discoverabilityLabel' | 'subtitle'
  > & {
    kind: 'action'
    handler: () => void
  }

export type BottomToolbarSubmenuData = BottomToolbarMenuEntry & {
  kind: 'submenu'
  inline?: boolean
  palette?: boolean
  children: (BottomToolbarMenuActionData | BottomToolbarSubmenuData)[]
}

export type BottomToolbarMenuData = BottomToolbarItemData & {
  kind: 'menu'
  title: string
  label: string
  destructive?: boolean
  inline?: boolean
  palette?: boolean
  elementSize?: MenuActionProps['preferredElementSize']
  children: (BottomToolbarMenuActionData | BottomToolbarSubmenuData)[]
}

export type BottomToolbarSpacerData = Pick<
  ToolbarItemProps,
  'identifier' | 'width' | 'sharesBackground' | 'hidden'
> & { kind: 'spacer' }

export type BottomToolbarSearchBarSlotData = Pick<
  ToolbarItemProps,
  'identifier' | 'hidesSharedBackground' | 'hidden'
> & { kind: 'searchBar'; sharesBackground: boolean }

export type BottomToolbarData =
  | BottomToolbarButtonData
  | BottomToolbarMenuData
  | BottomToolbarMenuActionData
  | BottomToolbarSubmenuData
  | BottomToolbarSpacerData
  | BottomToolbarSearchBarSlotData
