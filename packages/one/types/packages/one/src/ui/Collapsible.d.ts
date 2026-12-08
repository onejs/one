import { type ReactElement } from 'react';
import { type PartProps } from "./parts.js";
import type { CollapsiblePanelOwnProps, CollapsiblePanelState, CollapsibleRootOwnProps, CollapsibleState } from "./collapsibleTypes.js";
export type { CollapsibleOpenChangeDetails, CollapsibleOpenChangeReason, CollapsiblePanelState, CollapsibleState, } from "./collapsibleTypes.js";
export type CollapsibleRootProps = Omit<PartProps<CollapsibleState>, keyof CollapsibleRootOwnProps> & CollapsibleRootOwnProps;
export type CollapsiblePanelProps = Omit<PartProps<CollapsiblePanelState>, keyof CollapsiblePanelOwnProps> & CollapsiblePanelOwnProps;
export declare function Root({ open: openProp, defaultOpen, onOpenChange, disabled, ...props }: CollapsibleRootProps): ReactElement;
export declare function Trigger(props: PartProps<CollapsibleState>): ReactElement;
export declare function Panel({ keepMounted, id, ...props }: CollapsiblePanelProps): ReactElement | null;
