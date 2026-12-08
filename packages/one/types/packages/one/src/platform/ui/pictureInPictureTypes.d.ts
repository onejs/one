import type { WebViewProps } from "../viewAttributes.js";
import type { ReactNode } from 'react';
export type PictureInPictureProps = WebViewProps & {
    children?: ReactNode;
    active?: boolean;
    autoEnter?: boolean;
    onActiveChange?: (active: boolean) => void;
};
