import type { CodeThemeMode } from "../code/types.js";
import type { CSSProperties } from "../jsx.js";
export type CodeProps = {
    code: string;
    language?: string;
    theme?: CodeThemeMode;
    fileName?: string;
    showLineNumbers?: boolean;
    highlightLines?: readonly number[];
    streaming?: boolean;
    style?: CSSProperties;
};
export declare const Code: import("react").MemoExoticComponent<({ code, language, theme, fileName, showLineNumbers, highlightLines, style, }: CodeProps) => import("react").JSX.Element>;
