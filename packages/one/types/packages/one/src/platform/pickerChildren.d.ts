import type { PickerProps } from "./generated/controlTypes.js";
import type { ReactNode } from 'react';
interface PickerChildrenSlot {
    children?: ReactNode;
}
export type PickerWithChildrenProps = PickerProps & PickerChildrenSlot;
export {};
