export type PopoverAnchor = HTMLElement | {
    getBoundingClientRect(): DOMRect;
};
export declare function usePopoverAnchor(anchor: PopoverAnchor | null | undefined): {
    resolve: () => HTMLElement | null;
    node: import("react").JSX.Element | null;
};
