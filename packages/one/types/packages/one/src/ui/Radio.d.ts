import { type ReactElement } from 'react';
import { type PartProps } from "./parts.js";
import type { RadioIndicatorOwnProps, RadioOwnProps, RadioState } from "./radioTypes.js";
export type { RadioState } from "./radioTypes.js";
export type RadioRootProps = Omit<PartProps<RadioState>, keyof RadioOwnProps> & RadioOwnProps;
export type RadioIndicatorProps = PartProps<RadioState> & RadioIndicatorOwnProps;
export declare function Root({ value, disabled: disabledProp, ...props }: RadioRootProps): ReactElement;
export declare function Indicator({ keepMounted, ...props }: RadioIndicatorProps): ReactElement | null;
