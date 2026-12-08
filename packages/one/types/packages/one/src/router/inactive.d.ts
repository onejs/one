import { type ReactNode } from 'react';
export type InactiveMode = 'keep' | 'pause' | 'unmount';
export interface InactiveBoundaryProps {
    hidden: boolean;
    inactive?: InactiveMode;
    children?: ReactNode;
}

export declare function useInactive(mode?: InactiveMode): {
    hidden: boolean;
};
export declare function InactiveBoundary({ hidden, inactive, children, }: InactiveBoundaryProps): import("react").JSX.Element;
export declare function HostInactiveBoundary({ hidden, inactive, children, }: InactiveBoundaryProps): import("react").JSX.Element;
