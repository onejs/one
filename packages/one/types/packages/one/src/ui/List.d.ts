import { type ReactElement } from 'react';
import type { ListItemProps, ListRootProps } from "./listTypes.js";
export type { ListItemProps, ListRootProps } from "./listTypes.js";
export declare function Root({ children, onSelect, selectedValue, style, contentInset, scrollEnabled, 'data-testid': testID, ...target }: ListRootProps): ReactElement;
export declare function Item({ value, onSelect, disabled, children, style, 'data-testid': testID, ...target }: ListItemProps): ReactElement;
