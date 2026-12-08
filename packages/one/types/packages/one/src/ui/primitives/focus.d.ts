export declare function tabbables(container?: ParentNode): HTMLElement[];
export type FocusDirection = 'next' | 'previous' | 'first' | 'last';
export declare function focusAmong(list: readonly HTMLElement[], direction: FocusDirection, loop: boolean): HTMLElement | null;
export declare const focusUsable: (element: HTMLElement) => boolean;
export declare function focusTarget(container: ParentNode): HTMLElement;
export declare function focusLeftBehind(container: HTMLElement): boolean;
export declare function tabbableBeside(anchor: HTMLElement | null, popup: HTMLElement, backwards: boolean): HTMLElement | null;
