import { type ReactElement, type ReactNode } from 'react';
import { type PartProps } from "./parts.js";
import { type SliderOwnProps, type SliderState, type SliderValue } from "./sliderTypes.js";
export type { SliderState, SliderValue, SliderValueChangeDetails, SliderValueChangeReason, } from "./sliderTypes.js";
export type SliderRootProps<Value extends SliderValue = number> = Omit<PartProps<SliderState>, keyof SliderOwnProps | 'onChange' | 'children'> & SliderOwnProps<Value> & {
    children?: ReactNode;
};
export declare function Root<Value extends SliderValue = number>(props: SliderRootProps<Value>): ReactElement;
export declare function Control(props: PartProps<SliderState>): ReactElement;
export declare function Track(props: PartProps<SliderState>): ReactElement;
export declare function Indicator(props: PartProps<SliderState>): ReactElement;
export type SliderThumbState = SliderState & {
    index: number;
    value: number;
};
export declare function Thumb({ index, ...props }: PartProps<SliderThumbState> & {
    index?: number;
}): ReactElement;
export declare function Value({ children, ...props }: Omit<PartProps<SliderState>, 'children'> & {
    children?: (formatted: string[], values: readonly number[]) => ReactNode;
}): ReactElement;
