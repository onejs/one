import { type PartProps } from "./parts.js";
import type { ToastStore } from "./toastStore.js";
import type { ToastContentState, ToastObject, ToastPartState } from "./toastTypes.js";
export type RootContextValue = {
    toast: ToastObject;
    store: ToastStore;
    visibleIndex: number;
    expanded: boolean;
    setTitleId: (id: string | undefined) => void;
    setDescriptionId: (id: string | undefined) => void;
};
export declare const RootContext: import("react").Context<RootContextValue | null>;
export declare function useRoot(part: string): RootContextValue;
export declare function Content(props: PartProps<ToastContentState>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
export declare function Title({ children, ...props }: PartProps<ToastPartState>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>> | null;
export declare function Description({ children, ...props }: PartProps<ToastPartState>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>> | null;
export declare function Action({ children, ...props }: PartProps<ToastPartState>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>> | null;
export declare function Close(props: PartProps<ToastPartState>): import("react").ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
