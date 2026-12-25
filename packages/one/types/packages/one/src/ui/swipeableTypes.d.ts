import { type ReactNode } from 'react';
import type { SFSymbolName } from "../platform/types.js";
export type SwipeEdge = 'leading' | 'trailing';
export type SwipeableActionsProps = {
    edge: SwipeEdge;
    fullSwipe?: boolean;
    children?: ReactNode;
};
export type SwipeableActionProps = {
    children: string;
    color?: string;
    destructive?: boolean;
    skin?: string;
    ios?: {
        icon: SFSymbolName;
    };
    onAction(): void;
};
export type SwipeableAction = Omit<SwipeableActionProps, 'children'> & {
    title: string;
};
export declare function readSwipeable(children: ReactNode, Actions: (props: SwipeableActionsProps) => null, Action: (props: SwipeableActionProps) => null): {
    edges: Record<SwipeEdge, {
        actions: SwipeableAction[];
        fullSwipe: boolean;
    }>;
    row: ReactNode[];
};
