import { type ComponentType } from 'react';
import { type DOMTransport } from "./browserBridge.js";

export declare function mountDOMComponent(Component: ComponentType<any>, entryId: string): () => void;
