import { type ReactNode } from 'react';
export declare function ZoomLayer({ source: id, closing, onClosed, children, }: {
    source: string;
    closing: boolean;
    onClosed(): void;
    children: ReactNode;
}): import("react").JSX.Element;
export interface ZoomPresentationProps {
    source: string;
    open: boolean;
    children: ReactNode;
}
export declare function ZoomPresentation({ source, open, children }: ZoomPresentationProps): import("react").JSX.Element | null;
