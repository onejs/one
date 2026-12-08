import type { ElementProps, PartProps } from "./parts.js";
import type { ReactNode } from 'react';
export declare const TOAST_TIMEOUT = 5000;
export declare const TOAST_LIMIT = 3;
export type ToastCloseReason = 'dismiss' | 'timeout';
export type ToastSwipeDirection = 'up' | 'down' | 'left' | 'right';
export type ToastObject<Data extends object = object> = {
    id: string;
    title?: ReactNode;
    description?: ReactNode;
    type?: string;
    timeout?: number;
    priority?: 'low' | 'high';
    transitionStatus?: 'starting' | 'ending';
    updateKey?: number;
    limited?: boolean;
    height?: number;
    onClose?: (reason: ToastCloseReason) => void;
    onRemove?: () => void;
    actionProps?: Omit<ElementProps, 'onClick' | 'ref'> & {
        onClick?: () => void;
    };
    data?: Data;
};
export type ToastAddOptions<Data extends object = object> = Omit<ToastObject<Data>, 'id' | 'transitionStatus' | 'updateKey' | 'limited' | 'height'> & {
    id?: string;
};
export type ToastUpdateOptions<Data extends object = object> = Partial<Omit<ToastObject<Data>, 'id' | 'transitionStatus' | 'updateKey' | 'limited' | 'height'>>;
type PromiseStage<Value, Data extends object> = string | ToastUpdateOptions<Data> | ((value: Value) => string | ToastUpdateOptions<Data>);
export type ToastPromiseOptions<Value, Data extends object = object> = {
    loading: string | ToastUpdateOptions<Data>;
    success: PromiseStage<Value, Data>;
    error: PromiseStage<unknown, Data>;
};
export type ToastManagerEvent = {
    action: 'add';
    options: ToastAddOptions & {
        id: string;
    };
} | {
    action: 'close';
    id: string | undefined;
} | {
    action: 'update';
    id: string;
    updates: ToastUpdateOptions;
} | {
    action: 'promise';
    run: (promiser: ToastPromiser) => void;
};
type ToastPromiser = {
    promise: <Value>(promise: Promise<Value>, options: ToastPromiseOptions<Value>) => Promise<Value>;
};
export type ToastPosition = 'top-left' | 'top-center' | 'top-right' | 'bottom-left' | 'bottom-center' | 'bottom-right';
export type ToastProviderProps = {
    children?: ReactNode;
    toastManager?: ToastManager;
    timeout?: number;
    limit?: number;
    position?: ToastPosition;
    closeButton?: boolean;
};
export type ToastViewportProps = PartProps<ToastViewportState> & {
    offset?: number | {
        top?: number;
        right?: number;
        bottom?: number;
        left?: number;
    };
    unstyled?: boolean;
};
export type ToastListProps = {
    renderItem?: (item: {
        toast: ToastObject;
        index: number;
        handleClose: () => void;
    }) => ReactNode;
};
export type UseToastManager<Data extends object = object> = {
    toasts: ToastObject<Data>[];
    add: (options: ToastAddOptions<Data>) => string;
    close: (id?: string) => void;
    update: (id: string, updates: ToastUpdateOptions<Data> | ((previous: ToastObject<Data>) => ToastUpdateOptions<Data>)) => void;
    promise: <Value>(promise: Promise<Value>, options: ToastPromiseOptions<Value, Data>) => Promise<Value>;
};
export type ToastManager = {
    subscribe: (listener: (event: ToastManagerEvent) => void) => () => void;
    add: (options: ToastAddOptions) => string;
    close: (id?: string) => void;
    update: (id: string, updates: ToastUpdateOptions) => void;
    promise: <Value>(promise: Promise<Value>, options: ToastPromiseOptions<Value>) => Promise<Value>;
};
export type ToastViewportState = {
    expanded: boolean;
};
export type ToastRootState = {
    expanded: boolean;
    limited: boolean;
    type: string | undefined;
    swiping: boolean;
    swipeDirection: ToastSwipeDirection | undefined;
};
export type ToastContentState = {
    expanded: boolean;
    behind: boolean;
};
export type ToastPartState = {
    type: string | undefined;
};
export {};
