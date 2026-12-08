import { type ReactElement } from 'react';
import { type PartProps } from "./parts.js";
export type ListItemState = {
    disabled: boolean;
};
export type ListItemRootProps = PartProps<ListItemState> & {
    disabled?: boolean;
};
export declare function Root({ disabled, ...props }: ListItemRootProps): ReactElement;
export declare function Title(props: PartProps<ListItemState>): ReactElement;
export declare function Subtitle(props: PartProps<ListItemState>): ReactElement;
