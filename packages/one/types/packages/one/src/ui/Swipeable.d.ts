import { type ReactNode } from 'react';
import { type SwipeableActionProps, type SwipeableActionsProps } from "./swipeableTypes.js";
export declare function Root({ children }: {
    children: ReactNode;
}): ReactNode[] | import("react").JSX.Element;
export declare function Actions(_: SwipeableActionsProps): null;
export declare function Action(_: SwipeableActionProps): null;
