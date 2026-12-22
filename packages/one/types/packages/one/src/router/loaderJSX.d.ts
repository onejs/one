import * as React from 'react';
import type { JSXEnvelope } from "./loaderJSXTypes.js";
import type { InitialRouteData } from "../../../one-route-manifest/src/loaders.js";

export type RevivedLoaderData<T> = T extends JSXEnvelope ? React.ReactNode : T extends string | number | bigint | boolean | ((...args: any[]) => any) ? T : T extends readonly unknown[] ? {
    [K in keyof T]: RevivedLoaderData<T[K]>;
} : T extends object ? {
    [K in keyof T]: RevivedLoaderData<T[K]>;
} : T;
type ClientModule = Record<string, any>;
type ClientEntry = ClientModule | (() => Promise<ClientModule>);
export declare function registerLoaderClientModule(path: string, entry: ClientEntry): void;
export declare function registerLoaderClient(id: string, component: React.ComponentType<any>): void;
export type LoaderJSXSlots = Record<string, React.ComponentType<any> | React.ReactElement>;
export declare function isLoaderJSXEnvelope(value: unknown): value is JSXEnvelope;
export declare function reviveLoaderJSX(envelope: JSXEnvelope, slots?: LoaderJSXSlots): React.ReactNode;
export declare function reviveLoaderData<T>(data: T): RevivedLoaderData<T>;
export declare function ServerJSX(props: {
    value: JSXEnvelope;
    slots?: LoaderJSXSlots;
}): React.JSX.Element;
export {};
