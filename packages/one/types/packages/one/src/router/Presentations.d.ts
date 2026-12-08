import type { ScreenEntry } from "./Stack.js";
import type { UIKitStackOptions } from "./uikitStackTypes.js";
import type { ComponentType, ReactNode } from 'react';
export type ModalPresentationOptions = Pick<UIKitStackOptions, 'gestureEnabled' | 'title'>;
export type SheetPresentationOptions = ModalPresentationOptions & Pick<UIKitStackOptions, 'sheetAllowedDetents' | 'sheetGrabberVisible' | 'sheetCornerRadius' | 'sheetExpandsWhenScrolledToEdge'>;
type PresentationProps<Options> = {
    open: boolean;
    onOpenChange(open: boolean): void;
    options: Options;
    screen: ScreenEntry;
    children: ReactNode;
};
export type ModalPresentationProps = PresentationProps<ModalPresentationOptions>;
export type SheetPresentationProps = PresentationProps<SheetPresentationOptions>;
export type WebPresentations = {
    sheet?: ComponentType<SheetPresentationProps>;
    modal?: ComponentType<ModalPresentationProps>;
};
export type PresentationsProps = {
    web?: WebPresentations;
    children?: ReactNode;
};
export declare function Presentations({ web, children }: PresentationsProps): import("react").JSX.Element;
export declare function presentationType(presentation?: string): "modal" | "sheet" | undefined;
export declare function PresentationScreen({ screen, dismiss, }: {
    screen: ScreenEntry;
    dismiss: () => void;
}): import("react").JSX.Element;
export {};
