import { type ComponentType } from 'react';
import { type ScreenSet, type SplitControls } from "./routeRenderContext.js";
import { Protected, type LayoutNavigatorProps, type ScreenEntry, type StackScreenOptions } from "./Stack.js";
type Column = 'sidebar' | 'content' | 'detail';
export type ColumnVisibility = 'automatic' | 'all' | 'doubleColumn' | 'detailOnly';
export interface SplitProps extends LayoutNavigatorProps<StackScreenOptions> {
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
    stagedCard?: ScreenEntry;
    sidebar: ScreenEntry[];
    focusedSidebar: ScreenEntry | undefined;
    content: ScreenEntry | undefined;
    detail: ScreenEntry[];
    compactColumn: Column;
    sidebarWidth: SplitProps['sidebarWidth'];
    preferredCompactColumn: Column;
    controlsColumns: boolean;
    dismissTo(key: string, completedNatively?: boolean): void;
};
export declare const SplitHostContext: import("react").Context<ComponentType<SplitProps>>;
declare function SplitRoot(props: SplitProps): import("react").JSX.Element;
export declare function LayoutSplit(props: SplitProps & {
    Host?: ComponentType<SplitHostProps>;
    collapsed?: boolean;
}): import("react").JSX.Element | null;
export declare const Split: typeof SplitRoot & {
    Screen: import("./Stack.js").NavigatorScreen<StackScreenOptions>;
    Protected: typeof Protected;
};
export {};
