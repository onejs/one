import type { CSSProperties, Ref } from 'react';
export declare const focusDOMInput: unique symbol;
export type WebViewNavigation = {
    url: string;
    title?: string;
    canGoBack: boolean;
    canGoForward: boolean;
};
export type WebViewHandle = {
    goBack(): void;
    goForward(): void;
    reload(): void;
    evaluate(script: string): void;
    postMessage(data: string): void;
};
type WebViewEvents = {
    onNavigate?(state: WebViewNavigation): void;
    onLoadStart?(): void;
    onLoadEnd?(): void;
    onError?(message: string): void;
    onHttpError?(statusCode: number): void;
    onMessage?(data: string): void;
    onProcessTerminate?(): void;
    onScroll?(offset: WebViewScroll): void;
};
export type WebViewScroll = {
    x: number;
    y: number;
};
export type WebViewInset = {
    top?: number;
    right?: number;
    bottom?: number;
    left?: number;
};
export type WebViewSource = string | {
    html: string;
    baseUrl?: string;
};
export type WebViewProps = WebViewEvents & {
    source: WebViewSource;
    script?: string;
    style?: CSSProperties;
    inset?: WebViewInset;
    swipeNavigation?: boolean;
    id?: string;
    ref?: Ref<WebViewHandle>;
};
export declare function nativeWebViewSource(source: WebViewSource): {
    html: string;
    baseUrl?: string;
} | {
    uri: string;
};
export declare function postMessageScript(data: string): string;
export declare function webViewEventOptions(events: WebViewEvents): {
    onLoadingStart: boolean;
    onLoadingFinish: boolean;
    onLoadingError: boolean;
    onHttpError: boolean;
    messagingEnabled: boolean;
    onMessage: boolean;
    onContentProcessDidTerminate: boolean;
    onRenderProcessGone: boolean;
    onScroll: boolean;
};
export declare function dispatchWebViewEvent(props: WebViewEvents, event: string, payload: Record<string, unknown>): void;
export {};
