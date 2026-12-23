import { type MetaThemeProps, type Scheme, type SchemeProviderProps } from "./schemeStore.js";
export type { Scheme, SchemeSetting, UserScheme } from "./schemeStore.js";
export declare const { getSystemScheme, getUserScheme, onUserSchemeChange, setUserScheme, useSystemScheme, useUserScheme, }: {
    applyProvider: (force: Scheme | undefined, fallback: Scheme | undefined) => () => void;
    getSystemScheme: () => Scheme;
    getUserScheme: () => Pick<import("./schemeStore.js").UserScheme, "setting" | "value">;
    onUserSchemeChange: (listener: (setting: import("./schemeStore.js").SchemeSetting, value: Scheme) => void) => () => void;
    readPreference: () => import("./schemeStore.js").SchemeSetting | undefined;
    setUserScheme: (setting: import("./schemeStore.js").SchemeSetting) => void;
    useSystemScheme: () => Scheme;
    useUserScheme: () => import("./schemeStore.js").UserScheme;
};
export declare function SchemeProvider({ children, getClassName, defaultScheme, forceScheme, }: SchemeProviderProps): import("react").JSX.Element;
export declare function MetaTheme({ color, darkColor, lightColor }: MetaThemeProps): import("react").JSX.Element;
