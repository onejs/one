import { type ReactNode } from 'react';
import type { SFSymbolName } from "../generated/sfSymbolNames.js";
export type WidgetStyle = {
    color?: string;
    backgroundColor?: string;
    fontSize?: number;
    fontWeight?: 'regular' | 'medium' | 'semibold' | 'bold';
    fontDesign?: 'default' | 'rounded' | 'serif' | 'monospaced';
    padding?: number;
    borderRadius?: number;
    spacing?: number;
    width?: number;
    height?: number;
    opacity?: number;
    lineLimit?: number;
    alignment?: 'leading' | 'center' | 'trailing';
};
type WidgetProps = {
    children?: ReactNode;
    style?: WidgetStyle;
};
type ImageProps = Omit<WidgetProps, 'children'> & {
    systemName: SFSymbolName;
};
type ProgressProps = Omit<WidgetProps, 'children'> & {
    value: number;
    total?: number;
};
type ShapeProps = Omit<WidgetProps, 'children'> & {
    fill?: string;
    cornerRadius?: number;
};
type LinkProps = WidgetProps & {
    url: string;
};
type ButtonProps = WidgetProps & {
    action: string;
    value?: string;
};
declare module 'react' {
    namespace JSX {
        interface IntrinsicElements {
            'one-widget-text': WidgetProps;
            'one-widget-vstack': WidgetProps;
            'one-widget-hstack': WidgetProps;
            'one-widget-zstack': WidgetProps;
            'one-widget-spacer': Omit<WidgetProps, 'children'>;
            'one-widget-divider': Omit<WidgetProps, 'children'>;
            'one-widget-image': ImageProps;
            'one-widget-progress': ProgressProps;
            'one-widget-gauge': ProgressProps;
            'one-widget-circle': ShapeProps;
            'one-widget-rectangle': ShapeProps;
            'one-widget-rounded-rectangle': ShapeProps;
            'one-widget-link': LinkProps;
            'one-widget-button': ButtonProps;
        }
    }
}
export declare const WidgetUI: Readonly<{
    Text: (props: WidgetProps) => import("react").DOMElement<WidgetProps, Element>;
    VStack: (props: WidgetProps) => import("react").DOMElement<WidgetProps, Element>;
    HStack: (props: WidgetProps) => import("react").DOMElement<WidgetProps, Element>;
    ZStack: (props: WidgetProps) => import("react").DOMElement<WidgetProps, Element>;
    Spacer: (props: Omit<WidgetProps, "children">) => import("react").DOMElement<Omit<WidgetProps, "children">, Element>;
    Divider: (props: Omit<WidgetProps, "children">) => import("react").DOMElement<Omit<WidgetProps, "children">, Element>;
    Image: (props: ImageProps) => import("react").DOMElement<ImageProps, Element>;
    Progress: (props: ProgressProps) => import("react").DOMElement<ProgressProps, Element>;
    Gauge: (props: ProgressProps) => import("react").DOMElement<ProgressProps, Element>;
    Circle: (props: ShapeProps) => import("react").DOMElement<ShapeProps, Element>;
    Rectangle: (props: ShapeProps) => import("react").DOMElement<ShapeProps, Element>;
    RoundedRectangle: (props: ShapeProps) => import("react").DOMElement<ShapeProps, Element>;
    Link: (props: LinkProps) => import("react").DOMElement<LinkProps, Element>;
    Button: (props: ButtonProps) => import("react").DOMElement<ButtonProps, Element>;
}>;
export type ActivityView = {
    lockScreen: ReactNode;
    compactLeading?: ReactNode;
    compactTrailing?: ReactNode;
    minimal?: ReactNode;
    expandedLeading?: ReactNode;
    expandedTrailing?: ReactNode;
    expandedBottom?: ReactNode;
};
type Node = {
    type: string;
    text?: string;
    style?: WidgetStyle;
    children?: Node[];
    systemName?: string;
    value?: number | string;
    total?: number;
    fill?: string;
    cornerRadius?: number;
    url?: string;
    action?: string;
};
export declare function encodeWidgetView(view: ReactNode): string;
export type ActivityContentState = {
    status: string;
    value: string;
    layout: Record<keyof ActivityView, Node | null> & {
        lockScreen: Node;
    };
};
export declare function encodeActivityView(view: ActivityView): string;
export declare function activityContentState(view: ActivityView): ActivityContentState;
export {};
