import { type ReactElement, type ReactNode, type Ref, type RefCallback, type SyntheticEvent } from 'react';
import { type StyleInput } from "../style/index.js";
import type { PartElementProps } from "../jsx.js";
import type { Skin } from "../skin/types.js";
export type PartStyle<State> = StyleInput | ((state: State) => StyleInput);
type PartClassName<State> = string | ((state: State) => string | undefined);
export type ElementProps = PartElementProps;
type OwnProps = Omit<ElementProps, 'style'> & {
    style?: StyleInput;
};
export declare const controlAttributes: {
    'data-one-ui-control': string;
};
type PartRender<State> = ReactElement<ElementProps> | ((props: ElementProps, state: State) => ReactElement);
export type PartProps<State> = Omit<PartElementProps, 'style' | 'className'> & {
    style?: PartStyle<State>;
    className?: PartClassName<State>;
    render?: PartRender<State>;
    skin?: string;
};
export type PreventableEvent = SyntheticEvent & {
    preventOneHandler: () => void;
};
export declare function useMergedRefs<T>(a: Ref<T> | undefined, b: Ref<T> | undefined): RefCallback<T>;
export declare function mergeRefs<T>(...refs: (Ref<T> | undefined)[]): RefCallback<T>;
export declare function mergeProps(ours: OwnProps, theirs: OwnProps | undefined): OwnProps;
export declare function stateAttributes(attributes: Record<string, string | boolean | undefined>): Record<`data-${string}`, string>;
export declare function renderPart<State>(tag: string, state: State, own: OwnProps, props: PartProps<State>, name?: string): ReactElement;
type PartInput<State> = {
    tag: string;
    state: State;
    own: OwnProps;
    props: PartProps<State>;
};
export declare function RenderPart<State>({ tag, state, own, props, name, }: PartInput<State> & {
    name?: string;
}): ReactElement<unknown, string | import("react").JSXElementConstructor<any>>;
export declare function hasSkinRole(node: ReactNode, skin: Skin | null, own?: string): boolean;
export declare function hasCustomParts(node: ReactNode, parts: readonly ReactElement['type'][]): boolean;
export declare function textOf(node: ReactNode): string;
export {};
