import type { ColorValue, ViewProps } from "../../style/nativeStyleTypes.js";
import type { PresentationContentInteraction, Visibility } from "./swiftui.js";
import type { ReactNode } from 'react';
export type PresentationDetent = 'medium' | 'large' | {
    fraction: number;
} | {
    height: number;
};
export type PresentationBackgroundInteraction = 'automatic' | 'enabled' | 'disabled' | {
    enabledUpThrough: PresentationDetent;
};
export type PresentationSizing = 'automatic' | 'fitted' | 'form' | 'page';
export interface SheetProps extends ViewProps {
    isPresented: boolean;
    onIsPresentedChange: (value: boolean) => void;
    onDismiss?: () => void;
    revision?: number;
    fitToContents?: boolean;
    presentationDetents?: readonly PresentationDetent[];
    selectedDetent?: PresentationDetent;
    onSelectedDetentChange?: (detent: PresentationDetent) => void;
    detentRevision?: number;
    presentationDragIndicator?: Visibility;
    interactiveDismissDisabled?: boolean;
    presentationBackground?: ColorValue;
    presentationCornerRadius?: number;
    presentationBackgroundInteraction?: PresentationBackgroundInteraction;
    presentationContentInteraction?: PresentationContentInteraction;
    presentationSizing?: PresentationSizing;
    children: ReactNode;
}
export interface FullScreenCoverProps extends ViewProps {
    isPresented: boolean;
    onIsPresentedChange: (value: boolean) => void;
    onDismiss?: () => void;
    revision?: number;
    children: ReactNode;
}
