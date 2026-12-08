import { type ReactElement, type ReactNode } from 'react';
import { type PartProps } from "./parts.js";
import { type ProgressRootProps, type ProgressState } from "./progressTypes.js";
export type { ProgressRootProps, ProgressState, ProgressStatus } from "./progressTypes.js";
export declare function Root({ value, min, max, format, locale, children, 'aria-label': label, ...props }: ProgressRootProps): ReactElement;
export declare function Track(props: PartProps<ProgressState>): ReactElement;
export declare function Indicator(props: PartProps<ProgressState>): ReactElement;
export declare function Label({ id, ...props }: PartProps<ProgressState>): ReactElement;
export declare function Value({ children, ...props }: Omit<PartProps<ProgressState>, 'children'> & {
    children?: (formatted: string, value: number | null) => ReactNode;
}): ReactElement;
