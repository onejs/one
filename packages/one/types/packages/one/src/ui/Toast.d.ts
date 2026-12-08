import { type PartProps } from "./parts.js";
import { type ToastListProps, type ToastObject, type ToastProviderProps, type ToastRootState, type ToastSwipeDirection, type ToastViewportProps, type UseToastManager } from "./toastTypes.js";
export { Action, Close, Content, Description, Title } from "./toastContent.js";
export { createToastManager } from "./toastStore.js";
export type { ToastAddOptions, ToastCloseReason, ToastContentState, ToastListProps, ToastPartState, ToastPosition, ToastProviderProps, ToastRootState, ToastViewportProps, ToastViewportState, ToastManager, ToastObject, ToastPromiseOptions, ToastSwipeDirection, ToastUpdateOptions, UseToastManager, } from "./toastTypes.js";
export declare function Provider({ timeout, limit, toastManager, position, closeButton, children, }: ToastProviderProps): import("react").JSX.Element;
export declare function useToastManager(): UseToastManager;
export declare function Viewport({ children, offset, unstyled, ...props }: ToastViewportProps): import("react").JSX.Element;
export declare function List({ renderItem }: ToastListProps): import("react").JSX.Element;
export declare function Root({ toast, swipeDirection, ...props }: PartProps<ToastRootState> & {
    toast: ToastObject;
    swipeDirection?: ToastSwipeDirection | ToastSwipeDirection[];
}): import("react").JSX.Element;
