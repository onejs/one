import type { DOMError, DOMValue } from "./types.js";
export declare const DOM_PROTOCOL_VERSION = 1;
export type DOMState = {
    revision: number;
    props: Record<string, DOMValue>;
    actions: string[];
};
type Envelope = {
    version: typeof DOM_PROTOCOL_VERSION;
    epoch: string;
};
type DOMBootstrap = Envelope & DOMState & {
    entryId: string;
    os: 'ios' | 'android';
};
export type DOMResult = {
    status: 'value';
    value: DOMValue;
} | {
    status: 'void';
} | {
    status: 'error';
    error: DOMError;
};
export type DOMMessage = Envelope & ({
    type: 'ready';
    revision: number;
} | ({
    type: 'state';
} & DOMState) | {
    type: 'call';
    requestId: string;
    name: string;
    args: DOMValue[];
} | {
    type: 'result';
    requestId: string;
    result: DOMResult;
} | {
    type: 'handle';
    methods: string[];
} | {
    type: 'size';
    width: number;
    height: number;
} | {
    type: 'error';
    error: DOMError;
} | {
    type: 'dispose';
});
export declare function parseBootstrap(value: unknown, entryId: string): DOMBootstrap;
export declare function parseMessage(raw: string): DOMMessage;
export {};
