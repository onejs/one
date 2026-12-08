import { Protected, Screen, type LayoutNavigatorProps, type UseStackResult } from "./Stack.js";
export interface UseDrawerResult extends UseStackResult {
    isOpen: boolean;
    open(): void;
    close(): void;
    toggle(): void;
}
export declare function useDrawer(): UseDrawerResult;
type DrawerProps = LayoutNavigatorProps & {
    defaultStatus?: 'open' | 'closed';
};
declare function DrawerLayout({ defaultStatus, ...props }: DrawerProps): import("react").JSX.Element | null;
export declare const Drawer: typeof DrawerLayout & {
    Screen: typeof Screen;
    Protected: typeof Protected;
};
export default Drawer;
