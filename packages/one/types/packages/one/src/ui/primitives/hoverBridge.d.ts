export declare function trackHoverBridge(elements: ReadonlyArray<Element | null>, leaving: {
    relatedTarget: EventTarget | null;
    clientX?: number;
    clientY?: number;
}, onLeave: () => void): () => void;
type Point = {
    x: number;
    y: number;
};
export declare function createTimer(): {
    start: (run: () => void, ms: number) => void;
    cancel: () => void;
};
export declare const AIM_REST_MS = 40;
export declare function aimAt(from: Point & {
    timeStamp: number;
}, submenu: Element): (x: number, y: number, t?: number) => boolean;
export {};
