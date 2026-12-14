
import { type ReactNode } from 'react';
import { type PartProps } from "./parts.js";
import { type ChangeDetails } from "./primitives/changeDetails.js";
import { type SheetInset } from "./primitives/sheetInset.js";
import type { CSSProperties } from "../jsx.js";
import type { SheetProps } from "../platform/generated/sheetTypes.js";
export type { SheetInset, SheetInsetSide, SheetInsetValue } from "./primitives/sheetInset.js";
export type DialogOpenChangeReason = 'trigger-press' | 'escape-key' | 'outside-press' | 'close-press' | 'swipe';
export type DialogChangeDetails = ChangeDetails<DialogOpenChangeReason>;
export type DialogPresentation = 'card' | 'sheet' | 'cover' | 'adaptive';
type ResolvedPresentation = Exclude<DialogPresentation, 'adaptive'>;
export type DialogState = {
    open: boolean;
    presentation: ResolvedPresentation;
    nested: boolean;
    nestedDialogOpen: boolean;
};
export declare function useDialogPresentation(): ResolvedPresentation;
export declare function useDialogScrollIntoView(): () => void;
export type DialogRootProps = {
    open: boolean;
    onOpenChange: (open: boolean, details: DialogChangeDetails) => void;
    onOpenChangeComplete?: (open: boolean) => void;
    presentation?: DialogPresentation;
    modal?: boolean;
    snapPoints?: readonly number[];
    defaultSnapPoint?: number;
    inset?: SheetInset;
    initialFocus?: 'first' | 'popup';
    children: ReactNode;
};
export declare function Root({ open, onOpenChange, onOpenChangeComplete, presentation: requestedPresentation, modal, snapPoints, defaultSnapPoint, inset, initialFocus, children, }: DialogRootProps): import("react").JSX.Element;
export declare function Trigger(props: PartProps<DialogState>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
export declare function Viewport({ keepMounted, nativeSheet: _nativeSheet, ...props }: PartProps<DialogState> & {
    keepMounted?: boolean;
    nativeSheet?: Pick<SheetProps, 'presentationDragIndicator' | 'presentationContentInteraction'>;
}): import("react").JSX.Element | null;
export declare function Backdrop({ forceRender, onClick, onPointerDown, ...props }: PartProps<DialogState> & {
    forceRender?: boolean;
}): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
export declare function Popup({ scrollbarWidth, ...props }: PartProps<DialogState> & {
    scrollbarWidth?: CSSProperties['scrollbarWidth'];
}): import("react").JSX.Element;
export declare function Title(props: PartProps<DialogState>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
export declare function Description(props: PartProps<DialogState>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
export declare function Close(props: PartProps<DialogState>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
