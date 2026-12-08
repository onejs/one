import type { StyleProp, ViewStyle } from "../style/nativeStyleTypes.js";
import type { HingeState } from "./adaptive/types.js";
import type { OneNativeStyle } from "./generated/controlTypes.js";
import type { ReactNode } from 'react';
export type ArrangementViewStyle = 'automatic' | 'split' | 'overlay' | {
    kind: 'automatic';
} | {
    kind: 'split';
    axes?: ('horizontal' | 'vertical')[] | 'horizontal' | 'vertical' | 'both';
} | {
    kind: 'overlay';
    axes?: ('horizontal' | 'vertical')[] | 'horizontal' | 'vertical' | 'both';
};
export type SplitLayoutRatio = number | {
    minHorizontal?: number;
    idealHorizontal?: number;
    maxHorizontal?: number;
    minVertical?: number;
    idealVertical?: number;
    maxVertical?: number;
};
export interface SplitLayoutSize {
    minWidth?: number;
    idealWidth?: number;
    maxWidth?: number;
    minHeight?: number;
    idealHeight?: number;
    maxHeight?: number;
}
export type SplitFixedLayoutSize = boolean | {
    horizontal?: boolean;
    vertical?: boolean;
};
export type OverlayArrangementEdge = 'top' | 'bottom';
export interface ArrangementPaneProps {
    children?: ReactNode;
    splitArrangementLayoutRatio?: SplitLayoutRatio;
    splitArrangementLayoutSize?: SplitLayoutSize;
    splitArrangementFixedLayoutSize?: SplitFixedLayoutSize;
    overlayArrangementEdge?: OverlayArrangementEdge;
    testID?: string;
}
export interface ArrangementViewProps {
    children?: ReactNode;
    primary?: ReactNode;
    secondary?: ReactNode;
    leading?: ReactNode;
    detail?: ReactNode;
    arrangementViewStyle?: ArrangementViewStyle;
    splitArrangementLayoutRatio?: SplitLayoutRatio;
    splitArrangementLayoutSize?: SplitLayoutSize;
    splitArrangementFixedLayoutSize?: SplitFixedLayoutSize;
    overlayArrangementEdge?: OverlayArrangementEdge;
    swiftStyle?: OneNativeStyle;
    style?: StyleProp<ViewStyle>;
    testID?: string;
    onHingeChange?: (hinge: HingeState | null) => void;
}
