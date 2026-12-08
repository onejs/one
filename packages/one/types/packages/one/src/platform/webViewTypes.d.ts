import type { CSSProperties, Ref } from 'react';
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
    evaluateJavaScript(source: string): void;
};
type WebViewEvents = {
    onNavigationStateChange?(state: WebViewNavigation): void;
    onLoadStart?(): void;
    onLoadEnd?(): void;
    onError?(description: string): void;
    onHttpError?(statusCode: number): void;
    onScroll?(offset: {
        x: number;
        y: number;
    }): void;
    onMessage?(data: string): void;
    onProcessTerminate?(): void;
};
export type WebViewProps = WebViewEvents & {
    source: {
        uri: string;
    } | {
        html: string;
        baseUrl?: string;
    };
    style?: CSSProperties;
    testID?: string;
    ref?: Ref<WebViewHandle>;
    injectedJavaScript?: string;
};
export declare function webViewEventOptions(events: WebViewEvents): {
    onLoadingStart: boolean;
    onLoadingFinish: boolean;
    onLoadingError: boolean;
    onHttpError: boolean;
    onScroll: boolean;
    messagingEnabled: boolean;
    onMessage: boolean;
    onContentProcessDidTerminate: boolean;
    onRenderProcessGone: boolean;
};
export declare function dispatchWebViewEvent(props: WebViewEvents, event: string, payload: Record<string, unknown>): void;
export {};
