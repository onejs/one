import type { CSSProperties } from "../jsx.js";
import type { OneInteractionTargetProps } from "../platform/profiler/types.js";
import type { ReactNode } from 'react';
type ListContentInset = Partial<{
    top: number;
    right: number;
    bottom: number;
    left: number;
}>;
export type ListRootProps = OneInteractionTargetProps & {
    children?: ReactNode;
    onSelect?: (value: string) => void;
    selectedValue?: string | null;
    style?: CSSProperties;
    contentInset?: ListContentInset;
    scrollEnabled?: boolean;
    'data-testid'?: string;
};
export type ListItemProps = OneInteractionTargetProps & {
    value?: string;
    onSelect?: () => void;
    disabled?: boolean;
    children?: ReactNode;
    style?: CSSProperties;
    'data-testid'?: string;
};
export {};
