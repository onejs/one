import { type WebViewProps as CommonWebViewProps } from "./webViewTypes.js";
export type { WebViewHandle, WebViewNavigation } from "./webViewTypes.js";
type Insets = {
    top?: number;
    right?: number;
    bottom?: number;
    left?: number;
};
export type WebViewProps = CommonWebViewProps & {
    contentInset?: Insets;
    scrollIndicatorInsets?: Insets;
    allowsBackForwardNavigationGestures?: boolean;
    scrollEnabled?: boolean;
};
export declare function WebView({ source, style, testID, ref, contentInset, scrollIndicatorInsets, allowsBackForwardNavigationGestures, scrollEnabled, injectedJavaScript, ...callbacks }: WebViewProps): import("react").JSX.Element;
