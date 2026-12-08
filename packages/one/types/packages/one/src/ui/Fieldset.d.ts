import { type ReactElement } from 'react';
import { type PartProps } from "./parts.js";
export type FieldsetState = {
    disabled: boolean;
};
export type FieldsetRootProps = PartProps<FieldsetState> & {
    disabled?: boolean;
};
export declare function Root({ disabled, ...props }: FieldsetRootProps): ReactElement;
export declare function Legend({ id, ...props }: PartProps<FieldsetState>): ReactElement;
