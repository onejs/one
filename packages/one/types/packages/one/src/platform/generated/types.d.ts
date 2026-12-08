import type { ViewProps } from "../../style/nativeStyleTypes.js";
import type { SFSymbolName } from "./sfSymbolNames.js";
import type { MenuOrder, MenuActionDismissBehavior, ButtonRole, ControlGroupStyle } from "./swiftui.js";
import type { ReactNode } from 'react';
export type { MenuOrder, Visibility, MenuActionDismissBehavior, TabViewStyle, ButtonRole, TabRole, TabPlacement, AdaptableTabBarPlacement, TabCustomizationBehavior, TabSectionExpansion, SpringLoadingBehavior, ControlGroupStyle, Axis, Edge, PresentationAdaptation, PresentationContentInteraction, ColorScheme, DynamicTypeSize, ControlSize, PhotosPickerSelectionBehavior, EncodingDisambiguationPolicy, BackForwardNavigationGesturesBehavior, MagnificationGesturesBehavior, LinkPreviewBehavior, ElementFullscreenBehavior, ListStyle, ToolbarItemPlacement, SpacerSizing, ToolbarDefaultItemKind, PayWithApplePayButtonLabel, } from "./swiftui.js";
export interface SwiftMenuAction {
    type: 'action';
    id: string;
    title: string;
    systemImage?: SFSymbolName | '';
    role?: ButtonRole;
    disabled?: boolean;
    hidden?: boolean;
    help?: string;
    menuActionDismissBehavior?: MenuActionDismissBehavior;
}
export interface MenuToggle {
    type: 'toggle';
    id: string;
    title: string;
    systemImage?: SFSymbolName | '';
    values: readonly boolean[];
    disabled?: boolean;
    hidden?: boolean;
    help?: string;
    menuActionDismissBehavior?: MenuActionDismissBehavior;
}
export interface MenuSubmenu {
    type: 'submenu';
    id: string;
    title: string;
    systemImage?: SFSymbolName | '';
    disabled?: boolean;
    hidden?: boolean;
    help?: string;
    menuOrder?: MenuOrder;
    menuActionDismissBehavior?: MenuActionDismissBehavior;
    children: readonly MenuItem[];
}
export interface MenuSection {
    type: 'section';
    id: string;
    title?: string;
    hidden?: boolean;
    children: readonly MenuItem[];
}
export interface MenuControlGroup {
    type: 'controlGroup';
    id: string;
    title?: string;
    systemImage?: SFSymbolName | '';
    disabled?: boolean;
    hidden?: boolean;
    controlGroupStyle?: ControlGroupStyle;
    children: readonly MenuItem[];
}
export interface MenuPicker {
    type: 'picker';
    id: string;
    title: string;
    systemImage?: SFSymbolName | '';
    selection: string;
    disabled?: boolean;
    hidden?: boolean;
    help?: string;
    children: readonly SwiftMenuAction[];
}
export interface MenuDivider {
    type: 'divider';
    id: string;
}
export type MenuItem = SwiftMenuAction | MenuToggle | MenuSubmenu | MenuSection | MenuControlGroup | MenuPicker | MenuDivider;
export interface MenuProps extends ViewProps {
    items: readonly MenuItem[];
    onAction: (id: string) => void;
    primaryAction?: () => void;
    onValueChange?: (id: string, value: boolean, sourceIndex: number) => void;
    onPickerChange?: (id: string, value: string) => void;
    accessibilityLabel: string;
    revision?: number;
    disabled?: boolean;
    menuOrder?: MenuOrder;
    menuActionDismissBehavior?: MenuActionDismissBehavior;
    children: ReactNode;
}
export type ContextMenuProps = Omit<MenuProps, 'accessibilityLabel' | 'primaryAction'> & {
    accessibilityLabel?: string;
    preview?: ReactNode;
};
