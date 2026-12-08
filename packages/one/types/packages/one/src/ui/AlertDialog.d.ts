import { type DialogRootProps, type DialogState } from "./Dialog.js";
import { type PartProps } from "./parts.js";
export { Popup, Title, Description, Trigger } from "./Dialog.js";
export type { DialogChangeDetails as AlertDialogChangeDetails, DialogOpenChangeReason as AlertDialogOpenChangeReason, DialogState as AlertDialogState, } from "./Dialog.js";
export declare function Root(props: Omit<DialogRootProps, 'snapPoints' | 'inset'>): import("react").JSX.Element;
export declare function Viewport(props: PartProps<DialogState>): import("react").JSX.Element;
export declare function Backdrop({ onClick, ...props }: PartProps<DialogState> & {
    forceRender?: boolean;
}): import("react").JSX.Element;
export declare function Close({ destructive: _destructive, cancel: _cancel, ...props }: PartProps<DialogState> & {
    destructive?: boolean;
    cancel?: boolean;
}): import("react").JSX.Element;
