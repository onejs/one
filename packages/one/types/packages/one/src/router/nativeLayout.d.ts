import { type ReactNode } from 'react';
export { navigateNativeRoute } from "./nativeRouteNavigation.js";
export { useParams } from "./hooks.js";
export declare function NativeLayout({ render }: {
    render: (slotName: string) => ReactNode;
}): import("react").JSX.Element;
