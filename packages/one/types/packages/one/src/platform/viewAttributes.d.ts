import type { ViewProps } from "../style/nativeStyleTypes.js";
import type { AriaAttributes, AriaRole } from 'react';
type NativeAttribute = 'testID' | 'nativeID' | 'accessible' | 'accessibilityLabel' | 'accessibilityHint' | 'accessibilityRole' | 'accessibilityState' | 'accessibilityValue' | 'accessibilityElementsHidden' | 'importantForAccessibility' | 'pointerEvents';
type ViewAttributes = Pick<AriaAttributes, 'aria-label' | 'aria-description' | 'aria-hidden' | 'aria-disabled' | 'aria-selected' | 'aria-checked' | 'aria-expanded' | 'aria-busy' | 'aria-valuenow' | 'aria-valuemin' | 'aria-valuemax' | 'aria-valuetext'> & {
    'data-testid'?: string;
    id?: string;
    role?: AriaRole;
};
export type WebViewProps<Props = ViewProps> = Omit<Props, NativeAttribute | keyof ViewAttributes> & ViewAttributes;
export declare function nativeViewProps<Props extends ViewAttributes>({ 'data-testid': testID, id: nativeID, role, 'aria-label': accessibilityLabel, 'aria-description': accessibilityHint, 'aria-hidden': hidden, 'aria-busy': busy, 'aria-checked': checked, 'aria-disabled': disabled, 'aria-expanded': expanded, 'aria-selected': selected, 'aria-valuemin': min, 'aria-valuemax': max, 'aria-valuenow': now, 'aria-valuetext': text, ...props }: Props): Omit<Props, "aria-busy" | "aria-checked" | "aria-description" | "aria-disabled" | "aria-expanded" | "aria-hidden" | "aria-label" | "aria-selected" | "aria-valuemax" | "aria-valuemin" | "aria-valuenow" | "aria-valuetext" | "data-testid" | "id" | "role"> & {
    testID: string | undefined;
    nativeID: string | undefined;
    accessibilityLabel: string | undefined;
    accessibilityHint: string | undefined;
    accessibilityRole: ("adjustable" | "alert" | "button" | "checkbox" | "combobox" | "grid" | "header" | "image" | "imagebutton" | "keyboardkey" | "link" | "menu" | "menubar" | "menuitem" | "none" | "progressbar" | "radio" | "radiogroup" | "scrollbar" | "search" | "spinbutton" | "summary" | "switch" | "tab" | "tablist" | "text" | "timer" | "togglebutton" | "toolbar") | undefined;
    accessibilityElementsHidden: boolean | undefined;
    importantForAccessibility: "no-hide-descendants" | undefined;
    accessibilityState: {
        busy: boolean | undefined;
        checked: "mixed" | boolean | undefined;
        disabled: boolean | undefined;
        expanded: boolean | undefined;
        selected: boolean | undefined;
    } | undefined;
    accessibilityValue: {
        min: number | undefined;
        max: number | undefined;
        now: number | undefined;
        text: string | undefined;
    } | undefined;
};
export declare function viewAttributes({ 'data-testid': testID, id, role, 'aria-label': label, 'aria-description': description, 'aria-hidden': hidden, 'aria-busy': busy, 'aria-checked': checked, 'aria-disabled': disabled, 'aria-expanded': expanded, 'aria-selected': selected, 'aria-valuemin': min, 'aria-valuemax': max, 'aria-valuenow': now, 'aria-valuetext': text, }: ViewAttributes): ViewAttributes;
export {};
