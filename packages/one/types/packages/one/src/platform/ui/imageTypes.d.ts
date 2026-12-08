import type { StyleProp, ViewStyle } from "../../style/nativeStyleTypes.js";
import type { WebViewProps } from "../viewAttributes.js";
export type ImageProps = Omit<WebViewProps, 'children' | 'style'> & {
    style?: StyleProp<Omit<ViewStyle, 'overflow'> & {
        overflow?: 'visible' | 'hidden';
    }>;
    alt?: string;
    onLoadStart?: () => void;
    onLoadEnd?: () => void;
    source: string | number | {
        uri: string;
    };
    resizeMode?: 'cover' | 'contain' | 'center' | 'stretch';
    recyclingKey?: string;
    onLoad?: (event: {
        nativeEvent: {
            source: {
                uri: string;
                width: number;
                height: number;
            };
        };
    }) => void;
    onError?: (event: {
        nativeEvent: {
            error: string;
        };
    }) => void;
};
