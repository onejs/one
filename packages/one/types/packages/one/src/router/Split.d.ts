import { type ComponentType } from 'react';
import { Protected, Screen, type LayoutNavigatorProps, type ScreenEntry, type UseStackResult } from "./Stack.js";
type Column = 'sidebar' | 'content' | 'detail';
type ColumnVisibility = 'automatic' | 'all' | 'doubleColumn' | 'detailOnly';
interface SplitProps extends LayoutNavigatorProps {
    sidebar?: readonly string[] | string;
    content?: string;
    sidebarWidth?: {
        min?: number;
        ideal: number;
        max?: number;
    };
    defaultColumnVisibility?: ColumnVisibility;
    columnVisibility?: ColumnVisibility;
    onColumnVisibilityChange?(visibility: ColumnVisibility): void;
    preferredCompactColumn?: Column;
}
interface UseSplitResult extends UseStackResult {
    collapsed: boolean;
    columnVisibility: ColumnVisibility;
    setColumnVisibility(visibility: ColumnVisibility): void;
    toggleSidebar(): void;
}
export type SplitHostProps = UseSplitResult & {
    sidebar: ScreenEntry[];
    focusedSidebar: ScreenEntry | undefined;
    content: ScreenEntry | undefined;
    detail: ScreenEntry[];
    compactColumn: Column;
    sidebarWidth: SplitProps['sidebarWidth'];
    preferredCompactColumn: Column;
    dismissTo(key: string, completedNatively?: boolean): void;
};
export declare const SplitHostContext: import("react").Context<{
    Host: ComponentType<SplitHostProps>;
    collapsed: boolean;
} | undefined>;
export declare function useSplit(): UseSplitResult;
declare function LayoutSplit(props: SplitProps): import("react").JSX.Element | null;
export declare const Split: typeof LayoutSplit & {
    Screen: typeof Screen;
    Protected: typeof Protected;
};
export {};
