import { type PartProps } from "./parts.js";
import type { ReactNode } from 'react';
export type ProgressStatus = 'indeterminate' | 'progressing' | 'complete';
export type ProgressState = {
    status: ProgressStatus;
    value: number | null;
    min: number;
    max: number;
};
type ProgressOwnProps = {
    value: number | null;
    min?: number;
    max?: number;
    format?: Intl.NumberFormatOptions;
    locale?: Intl.LocalesArgument;
};
export type ProgressRootProps = Omit<PartProps<ProgressState>, keyof ProgressOwnProps | 'children'> & ProgressOwnProps & {
    children?: ReactNode;
};
export declare function progressAttributes(state: ProgressState): Record<`data-${string}`, string>;
export declare function progressState(value: number | null, min: number, max: number): {
    status: ProgressStatus;
    value: number | null;
    min: number;
    max: number;
};
export declare function progressShare(value: number, min: number, max: number): number;
export declare function formatProgress(value: number | null, { min, max, format, locale }: Omit<ProgressOwnProps, 'value'>): string;
export {};
