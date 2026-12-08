import { type ComponentType, type ReactNode } from 'react';
import type { MenuActionProps } from "../platform/menu/types.js";
import type { ToolbarHostProps, ToolbarItemProps } from "../platform/toolbar/types.js";
import type { ColorValue, StyleProp, TextStyle } from "../style/nativeStyleTypes.js";
import type { ScreenOptions } from "./Stack.js";
import type { BarImageSource } from "./uikitStackTypes.js";
export declare const StackToolbarHostContext: import("react").Context<ComponentType<ToolbarHostProps> | null>;
export type StackToolbarPlacement = 'left' | 'right' | 'bottom';
export type StackToolbarVariant = NonNullable<ToolbarItemProps['barButtonItemStyle']>;
export type StackToolbarLabelProps = {
    children?: string;
};
export type StackToolbarProps = {
    placement?: StackToolbarPlacement;
    asChild?: boolean;
    children?: ReactNode;
};
type IconProps = {
    sf: string;
} | {
    xcasset: string;
    renderingMode?: 'template' | 'original';
} | {
    src: BarImageSource;
    renderingMode?: 'template' | 'original';
};
type BadgeProps = {
    children?: string;
    style?: StyleProp<Pick<TextStyle, 'color' | 'backgroundColor' | 'fontFamily' | 'fontSize' | 'fontWeight'>>;
};
type ActionProps = Pick<MenuActionProps, 'disabled' | 'destructive' | 'hidden' | 'isOn' | 'discoverabilityLabel' | 'subtitle'> & {
    'aria-label'?: string;
    'aria-description'?: string;
    children?: ReactNode;
    image?: BarImageSource;
    icon?: BarImageSource;
    iconRenderingMode?: 'template' | 'original';
    unstable_keepPresented?: boolean;
    onClick?: () => void;
};
type ItemProps = Omit<ActionProps, 'unstable_keepPresented' | 'isOn' | 'discoverabilityLabel' | 'subtitle'> & Pick<ToolbarItemProps, 'hidesSharedBackground'> & {
    tintColor?: ColorValue;
    variant?: StackToolbarVariant;
    identifier?: string;
    separateBackground?: boolean;
    style?: StyleProp<TextStyle>;
};
type PickerValue = string | number;
type PickerProps<Value extends PickerValue> = {
    value: Value;
    onValueChange(value: Value): void;
    children?: ReactNode;
};
type ButtonProps = ItemProps & Pick<ToolbarItemProps, 'selected'> & {
    value?: PickerValue;
};
type MenuProps = Omit<ItemProps, 'onClick'> & {
    title?: string;
    inline?: boolean;
    palette?: boolean;
    elementSize?: MenuActionProps['preferredElementSize'];
};
type SpacerProps = Pick<ToolbarItemProps, 'width' | 'hidden' | 'sharesBackground'>;
type SearchBarSlotProps = Pick<ItemProps, 'hidden' | 'hidesSharedBackground' | 'separateBackground'>;
declare function Picker<Value extends PickerValue>(_props: PickerProps<Value>): null;
declare function Button(_props: ButtonProps): null;
declare function Menu(_props: MenuProps): null;
declare function MenuItem(_props: ActionProps): null;
declare function Label(_props: StackToolbarLabelProps): null;
declare function Icon(_props: IconProps): null;
declare function Badge(_props: BadgeProps): null;
declare function Spacer(_props: SpacerProps): null;
declare function SearchBarSlot(_props: SearchBarSlotProps): null;
export declare function resolveToolbarParts({ children, icon, image, iconRenderingMode, }: ActionProps): {
    label: string;
    icon: "" | 0 | IconProps | undefined;
    badge: BadgeProps | undefined;
};
export declare function stackToolbarOptions({ placement, asChild, children, }: StackToolbarProps): ScreenOptions;
declare function Toolbar(props: StackToolbarProps): import("react").JSX.Element | null;
export declare const StackToolbar: typeof Toolbar & {
    Picker: typeof Picker;
    Button: typeof Button;
    Menu: typeof Menu;
    MenuAction: typeof MenuItem;
    Label: typeof Label;
    Icon: typeof Icon;
    Badge: typeof Badge;
    Spacer: typeof Spacer;
    SearchBarSlot: typeof SearchBarSlot;
};
export type { BadgeProps as StackToolbarBadgeProps, ButtonProps as StackToolbarButtonProps, IconProps as StackToolbarIconProps, ActionProps as StackToolbarMenuActionProps, MenuProps as StackToolbarMenuProps, SearchBarSlotProps as StackToolbarSearchBarSlotProps, SpacerProps as StackToolbarSpacerProps, };
export type BottomToolbarHostProps = ToolbarHostProps;
type BottomToolbarItemData = Pick<ToolbarItemProps, 'identifier' | 'title' | 'systemImageName' | 'xcassetName' | 'image' | 'imageRenderingMode' | 'tintColor' | 'barButtonItemStyle' | 'hidesSharedBackground' | 'hidden' | 'disabled' | 'accessibilityLabel' | 'accessibilityHint'> & {
    sharesBackground: boolean;
};
export type BottomToolbarButtonData = BottomToolbarItemData & Pick<ToolbarItemProps, 'selected' | 'titleStyle'> & {
    kind: 'button';
    badgeConfiguration?: NonNullable<ToolbarItemProps['badgeConfiguration']> & {
        value: string;
    };
    handler: () => void;
};
type BottomToolbarMenuEntry = Pick<MenuActionProps, 'identifier' | 'icon' | 'xcassetName' | 'image' | 'imageRenderingMode' | 'destructive' | 'hidden' | 'accessibilityLabel' | 'accessibilityHint'> & {
    title: string;
};
export type BottomToolbarMenuActionData = BottomToolbarMenuEntry & Pick<MenuActionProps, 'disabled' | 'isOn' | 'keepPresented' | 'discoverabilityLabel' | 'subtitle'> & {
    kind: 'action';
    handler: () => void;
};
export type BottomToolbarSubmenuData = BottomToolbarMenuEntry & {
    kind: 'submenu';
    inline?: boolean;
    palette?: boolean;
    children: (BottomToolbarMenuActionData | BottomToolbarSubmenuData)[];
};
export type BottomToolbarMenuData = BottomToolbarItemData & {
    kind: 'menu';
    title: string;
    label: string;
    destructive?: boolean;
    inline?: boolean;
    palette?: boolean;
    elementSize?: MenuActionProps['preferredElementSize'];
    children: (BottomToolbarMenuActionData | BottomToolbarSubmenuData)[];
};
export type BottomToolbarSpacerData = Pick<ToolbarItemProps, 'identifier' | 'width' | 'sharesBackground' | 'hidden'> & {
    kind: 'spacer';
};
export type BottomToolbarSearchBarSlotData = Pick<ToolbarItemProps, 'identifier' | 'hidesSharedBackground' | 'hidden'> & {
    kind: 'searchBar';
    sharesBackground: boolean;
};
export type BottomToolbarData = BottomToolbarButtonData | BottomToolbarMenuData | BottomToolbarMenuActionData | BottomToolbarSubmenuData | BottomToolbarSpacerData | BottomToolbarSearchBarSlotData;
