type FocusContainer = Pick<Document, 'querySelectorAll'>;
export declare function tabbables(container?: FocusContainer): HTMLElement[];
export type FocusDirection = 'next' | 'previous' | 'first' | 'last';
export declare function focusAmong(list: readonly HTMLElement[], direction: FocusDirection, loop: boolean): HTMLElement | null;
export declare const focusUsable: (element: HTMLElement) => boolean;
export declare function focusTarget(container: FocusContainer): {};
export declare function focusLeftBehind(container: HTMLElement): boolean;
export declare function tabbableBeside(anchor: HTMLElement | null, popup: HTMLElement, backwards: boolean): HTMLElement | null;
export {};
