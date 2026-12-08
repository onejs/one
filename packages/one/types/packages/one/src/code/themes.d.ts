import type { CodeTheme, CodeThemeMode } from "./types.js";
export declare const LIGHT_CODE_THEME: CodeTheme;
export declare const DARK_CODE_THEME: CodeTheme;
export declare function resolveCodeTheme(theme: CodeThemeMode | undefined, dark: boolean): CodeTheme;
export declare function inferLanguageFromPath(path?: string): string | undefined;
