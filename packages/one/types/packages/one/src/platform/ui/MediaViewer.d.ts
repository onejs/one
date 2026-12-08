
import type { MediaViewerProps, MediaViewerThumbnailProps as NativeThumbnailProps } from "./mediaViewerTypes.js";
import type { ComponentPropsWithoutRef, CSSProperties } from 'react';
export type MediaViewerThumbnailProps = Omit<NativeThumbnailProps, 'style'> & Omit<ComponentPropsWithoutRef<'button'>, 'onClick' | 'children' | 'style'> & {
    style?: CSSProperties;
};
declare function Frame({ items, children, onError }: MediaViewerProps): import("react").JSX.Element;
declare function Thumbnail({ index, children, style, ...props }: MediaViewerThumbnailProps): import("react").JSX.Element;
export declare const MediaViewer: typeof Frame & {
    Thumbnail: typeof Thumbnail;
};
export type { MediaViewerItem, MediaViewerProps } from "./mediaViewerTypes.js";
