import type { CSSProperties, ReactElement, Ref } from 'react';
export type StageFit = 'contain' | 'pixel' | 'fill';
export type StageProps = {
    worker: string | URL | (() => Worker);
    width: number;
    height: number;
    fit?: StageFit;
    style?: CSSProperties;
    className?: string;
    'aria-label'?: string;
    onError?: (message: string) => void;
    ref?: Ref<StageHandle>;
};
export type StageHandle = {
    post(data: unknown, transfer?: Transferable[]): void;
};
export declare function Stage(props: StageProps): ReactElement;
