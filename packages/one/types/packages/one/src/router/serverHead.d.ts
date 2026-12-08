import { type ReactElement } from 'react';
export type ServerHeadInsertionCallback = () => ReactElement;
export declare const ServerHeadInsertions: import("react").Context<Map<string, ServerHeadInsertionCallback> | undefined>;
export declare function useServerHeadInsertion(callback: ServerHeadInsertionCallback): void;
