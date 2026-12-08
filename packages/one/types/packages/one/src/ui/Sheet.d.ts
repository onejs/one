import * as Dialog from "./Dialog.js";
import type { ComponentProps } from 'react';
export type SheetRootProps = Omit<ComponentProps<typeof Dialog.Root>, 'presentation'>;
export declare function Root(props: SheetRootProps): import("react").JSX.Element;
export { Backdrop, Close, Description, Popup, Title, Trigger, Viewport } from "./Dialog.js";
export type { SheetInset, SheetInsetSide, SheetInsetValue } from "./Dialog.js";
