import type { InlineStyle } from "./index.js";
import type { ReactNode } from 'react';
export type ColorValue = string | number | null;
export type StyleProp<T> = T | false | '' | null | void | readonly StyleProp<T>[];
type ViewLengths = 'paddingHorizontal' | 'paddingVertical' | 'marginHorizontal' | 'marginVertical' | 'paddingStart' | 'paddingEnd' | 'marginStart' | 'marginEnd';
type ViewNumbers = 'flex' | 'flexGrow' | 'flexShrink' | 'zIndex' | 'opacity' | 'elevation' | 'borderWidth' | 'borderTopWidth' | 'borderRightWidth' | 'borderBottomWidth' | 'borderLeftWidth' | 'borderStartWidth' | 'borderEndWidth' | 'outlineOffset' | 'outlineWidth' | 'shadowOpacity' | 'shadowRadius';
type ViewColors = 'backgroundColor' | 'borderColor' | 'shadowColor' | 'outlineColor' | 'borderTopColor' | 'borderRightColor' | 'borderBottomColor' | 'borderLeftColor' | 'borderStartColor' | 'borderEndColor';
type TransformOperation = {
    perspective: number;
} | {
    rotate: string;
} | {
    rotateX: string;
} | {
    rotateY: string;
} | {
    rotateZ: string;
} | {
    scale: number;
} | {
    scaleX: number;
} | {
    scaleY: number;
} | {
    translateX: number | string;
} | {
    translateY: number | string;
} | {
    skewX: string;
} | {
    skewY: string;
} | {
    matrix: readonly number[];
};
type ViewKeywords = {
    alignContent?: 'flex-start' | 'flex-end' | 'center' | 'stretch' | 'space-between' | 'space-around' | 'space-evenly';
    alignItems?: 'flex-start' | 'flex-end' | 'center' | 'stretch' | 'baseline';
    alignSelf?: 'auto' | 'flex-start' | 'flex-end' | 'center' | 'stretch' | 'baseline';
    backfaceVisibility?: 'visible' | 'hidden';
    borderCurve?: 'circular' | 'continuous';
    borderStyle?: 'solid' | 'dotted' | 'dashed';
    boxSizing?: 'border-box' | 'content-box';
    direction?: 'inherit' | 'ltr' | 'rtl';
    display?: 'none' | 'flex' | 'contents';
    flexDirection?: 'row' | 'row-reverse' | 'column' | 'column-reverse';
    flexWrap?: 'wrap' | 'nowrap' | 'wrap-reverse';
    isolation?: 'auto' | 'isolate';
    justifyContent?: 'flex-start' | 'flex-end' | 'center' | 'space-between' | 'space-around' | 'space-evenly';
    objectFit?: 'contain' | 'cover' | 'fill' | 'none' | 'scale-down';
    outlineStyle?: 'solid' | 'dotted' | 'dashed';
    overflow?: 'visible' | 'hidden' | 'scroll';
    pointerEvents?: 'auto' | 'none' | 'box-none' | 'box-only';
    position?: 'absolute' | 'relative' | 'static';
    cursor?: 'auto' | 'pointer';
    mixBlendMode?: 'normal' | 'multiply' | 'screen' | 'overlay' | 'darken' | 'lighten' | 'color-dodge' | 'color-burn' | 'hard-light' | 'soft-light' | 'difference' | 'exclusion' | 'hue' | 'saturation' | 'color' | 'luminosity' | 'plus-lighter';
    backgroundSize?: string;
    backgroundPosition?: string;
    objectPosition?: string;
    transform?: string | readonly TransformOperation[];
    transformOrigin?: string | [number | string, number | string, number | string];
    shadowOffset?: {
        width: number;
        height: number;
    };
};
export type ViewStyle<Color = ColorValue> = Omit<InlineStyle, ViewNumbers | ViewColors | keyof ViewKeywords> & Partial<Record<ViewLengths, number | string>> & Partial<Record<ViewNumbers, number>> & Partial<Record<ViewColors, Color>> & ViewKeywords;
type TextProperties<Color> = {
    color?: Color;
    fontSize?: number;
    fontStyle?: 'normal' | 'italic';
    fontWeight?: 'normal' | 'bold' | '100' | '200' | '300' | '400' | '500' | '600' | '700' | '800' | '900' | 100 | 200 | 300 | 400 | 500 | 600 | 700 | 800 | 900;
    letterSpacing?: number;
    lineHeight?: number;
    textAlign?: 'auto' | 'left' | 'right' | 'center' | 'justify';
    textDecorationLine?: 'none' | 'underline' | 'line-through' | 'underline line-through';
    textDecorationStyle?: 'solid' | 'double' | 'dotted' | 'dashed';
    textDecorationColor?: Color;
    textTransform?: 'none' | 'capitalize' | 'uppercase' | 'lowercase';
    userSelect?: 'auto' | 'text' | 'none' | 'all';
    verticalAlign?: 'auto' | 'top' | 'bottom' | 'middle';
};
export type TextStyle<Color = ColorValue> = Omit<ViewStyle<Color>, keyof TextProperties<Color>> & TextProperties<Color>;
export type LayoutChangeEvent = {
    nativeEvent: {
        layout: {
            x: number;
            y: number;
            width: number;
            height: number;
        };
    };
    timeStamp?: number;
};
export interface ViewProps {
    children?: ReactNode;
    style?: StyleProp<ViewStyle>;
    testID?: string;
    nativeID?: string;
    accessible?: boolean;
    accessibilityLabel?: string;
    accessibilityHint?: string;
    accessibilityRole?: AccessibilityRole;
    accessibilityState?: {
        busy?: boolean;
        checked?: boolean | 'mixed';
        disabled?: boolean;
        expanded?: boolean;
        selected?: boolean;
    };
    accessibilityValue?: {
        min?: number;
        max?: number;
        now?: number;
        text?: string;
    };
    accessibilityElementsHidden?: boolean;
    importantForAccessibility?: 'auto' | 'yes' | 'no' | 'no-hide-descendants';
    pointerEvents?: 'auto' | 'none' | 'box-none' | 'box-only';
    hitSlop?: number | {
        top?: number;
        left?: number;
        bottom?: number;
        right?: number;
    };
    collapsable?: boolean;
    focusable?: boolean;
    onLayout?(event: LayoutChangeEvent): void;
}
type AccessibilityRole = 'adjustable' | 'alert' | 'button' | 'checkbox' | 'combobox' | 'header' | 'image' | 'imagebutton' | 'keyboardkey' | 'link' | 'menu' | 'menubar' | 'menuitem' | 'none' | 'progressbar' | 'radio' | 'radiogroup' | 'scrollbar' | 'search' | 'spinbutton' | 'summary' | 'switch' | 'tab' | 'tablist' | 'text' | 'timer' | 'togglebutton' | 'toolbar' | 'grid';
export type ImageURISource = {
    uri?: string;
    width?: number;
    height?: number;
    scale?: number;
    headers?: Record<string, string>;
    method?: string;
    body?: string;
    bundle?: string;
    cache?: 'default' | 'reload' | 'force-cache' | 'only-if-cached';
};
export type ImageSourcePropType = number | ImageURISource | readonly ImageURISource[];
export {};
