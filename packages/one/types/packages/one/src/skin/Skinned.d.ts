import { type PartProps } from "../ui/parts.js";
import type { Value } from "../platform/valueContract.js";
import type { ReactElement } from 'react';
type SkinnedValue = string | number | boolean | undefined;
export type SkinnedState = Record<string, SkinnedValue | Pick<Value<SkinnedValue>, 'get' | 'subscribe'>>;
export declare function Skinned({ as, state, ...props }: PartProps<SkinnedState> & {
    as?: string;
    skin: string;
    state?: SkinnedState;
}): ReactElement;
export {};
