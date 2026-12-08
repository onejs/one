import { type ReactElement, type ReactNode, type Ref } from 'react';
import { type ItemEffect } from "./itemMotion.js";
type ChildRef = Ref<Element | null> | undefined;
type Child = ReactElement<{
    hidden?: boolean;
    ref?: ChildRef;
}>;
export type PresenceProps = {
    children?: ReactNode;
    outOfFlow?: boolean;
    exit?: ItemEffect;
};
export declare function Presence({ children, outOfFlow, exit: effect }: PresenceProps): Child[] | import("react").JSX.Element | null;
export {};
