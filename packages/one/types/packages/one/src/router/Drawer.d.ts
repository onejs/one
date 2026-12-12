import { Protected, Screen, type LayoutNavigatorProps } from "./Stack.js";
type DrawerProps = LayoutNavigatorProps & {
    defaultStatus?: 'open' | 'closed';
};
declare function DrawerLayout({ defaultStatus, ...props }: DrawerProps): import("react").JSX.Element | null;
export declare const Drawer: typeof DrawerLayout & {
    Screen: typeof Screen;
    Protected: typeof Protected;
};
export default Drawer;
