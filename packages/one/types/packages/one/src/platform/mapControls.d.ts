import type { MapProps } from "./generated/controlTypes.js";
import type { ReactNode } from 'react';
export interface MapControlsSlot {
    children?: ReactNode;
}
export type MapWithControlsProps = MapProps & MapControlsSlot;
