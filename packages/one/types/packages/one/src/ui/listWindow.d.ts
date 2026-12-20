export type ListWindow = {
    measure(index: number, height: number): void;
    setCount(count: number): void;
    offsetOf(index: number): number;
    dispose(): void;
};
export declare function createListWindow(viewport: HTMLElement, options: {
    count: number;
    estimatedRowHeight: number;
    overscan?: number;
}, onRange: (range: {
    first: number;
    end: number;
}) => void): Promise<ListWindow>;
