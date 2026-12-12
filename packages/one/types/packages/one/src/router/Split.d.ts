import { type ComponentType } from 'react';
import { type ScreenSet, type SplitControls } from "./routeRenderContext.js";
import { Protected, Screen, type LayoutNavigatorProps, type ScreenEntry } from "./Stack.js";
type Column = 'sidebar' | 'content' | 'detail';
export type ColumnVisibility = 'automatic' | 'all' | 'doubleColumn' | 'detailOnly';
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
export type SplitHostProps = ScreenSet & SplitControls & {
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
declare function LayoutSplit(props: SplitProps): import("react").JSX.Element | null;
export declare const Split: typeof LayoutSplit & {
    Screen: typeof Screen;
    Protected: typeof Protected;
};
export {};
