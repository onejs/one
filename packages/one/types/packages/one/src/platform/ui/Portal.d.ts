import type { PortalProps, PortalHostProps } from "./portalTypes.js";
export type { PortalProps, PortalHostProps } from "./portalTypes.js";
export declare function Portal({ hostName, name, children, style, ...props }: PortalProps): import("react").JSX.Element;
export declare function PortalHost({ name, children, style, ...props }: PortalHostProps): import("react").JSX.Element;
