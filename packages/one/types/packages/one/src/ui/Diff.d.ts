import { type ReactNode } from 'react';
import type { CodeThemeMode, DiffFile, DiffLine } from "../code/types.js";
import type { CSSProperties } from "../jsx.js";
export type DiffLayout = 'auto' | 'split' | 'stacked';
export type DiffProps = {
    oldFile?: DiffFile;
    newFile?: DiffFile;
    patch?: string;
    language?: string;
    layout?: DiffLayout;
    theme?: CodeThemeMode;
    showLineNumbers?: boolean;
    context?: number;
    renderAnnotation?: (line: DiffLine) => ReactNode;
    maxHeight?: number;
    style?: CSSProperties;
};
export declare const Diff: import("react").MemoExoticComponent<({ oldFile, newFile, patch, language, layout, theme, showLineNumbers, context, renderAnnotation, maxHeight, style, }: DiffProps) => import("react").JSX.Element>;
