import { type WebViewProps } from "./webViewTypes.js";
type Command = 'goBack' | 'goForward' | 'reload' | 'injectJavaScript';

export declare function WebView({ source, style, testID, ref, injectedJavaScript, ...callbacks }: WebViewProps): import("react").JSX.Element;
export {};
