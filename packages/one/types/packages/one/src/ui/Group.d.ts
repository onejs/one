import { type ReactElement } from 'react';
import { type GroupItemOwnProps, type GroupItemState, type GroupRootOwnProps, type GroupState } from "./groupContext.js";
import { type PartProps } from "./parts.js";
export type { GroupItemState, GroupState } from "./groupContext.js";
export type GroupRootProps = Omit<PartProps<GroupState>, keyof GroupRootOwnProps> & GroupRootOwnProps;
export type GroupItemProps = PartProps<GroupItemState> & GroupItemOwnProps;
export declare function Root({ orientation, disabled, children, ...props }: GroupRootProps): ReactElement;
export declare function Item({ forcePlacement, ...props }: GroupItemProps): ReactElement;
