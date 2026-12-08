import type { ViewProps } from "../../style/nativeStyleTypes.js";
import type { OneNativeStyle } from "./controlTypes.js";
import type { Edge, PresentationAdaptation } from "./swiftui.js";
import type { ReactNode } from 'react';
export interface PopoverProps extends ViewProps {
    swiftStyle?: OneNativeStyle;
    isPresented: boolean;
    onIsPresentedChange: (value: boolean) => void;
    revision?: number;
    arrowEdge?: Edge;
    presentationCompactAdaptation?: PresentationAdaptation;
    content: ReactNode;
    children: ReactNode;
}
