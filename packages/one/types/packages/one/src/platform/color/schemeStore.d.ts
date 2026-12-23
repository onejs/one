import type { ReactNode } from 'react';
export type Scheme = 'light' | 'dark';
export type SchemeSetting = Scheme | 'system';
export type UserScheme = {
    setting: SchemeSetting;
    value: Scheme;
    set(setting: SchemeSetting): void;
};
type SchemeListener = (setting: SchemeSetting, value: Scheme) => void;
export type SchemeProviderProps = {
    children?: ReactNode;
    getClassName?(name: Scheme): string;
    defaultScheme?: Scheme;
    forceScheme?: Scheme;
};
export type MetaThemeProps = {
    color?: string;
    darkColor: string;
    lightColor: string;
};
export declare const schemeKey = "vxrn-scheme";
export declare const SchemeContext: import("react").Context<Scheme | undefined>;
interface Adapter {
    read(): string | null;
    write(setting: SchemeSetting): void;
    system(): Scheme;
    subscribeSystem(listener: () => void): () => void;
    appearance?(setting: SchemeSetting): void;
    serverSnapshot?: boolean;
}
export declare function createSchemeStore(adapter: Adapter): {
    applyProvider: (force: Scheme | undefined, fallback: Scheme | undefined) => () => void;
    getSystemScheme: () => Scheme;
    getUserScheme: () => Pick<UserScheme, "setting" | "value">;
    onUserSchemeChange: (listener: SchemeListener) => () => void;
    readPreference: () => SchemeSetting | undefined;
    setUserScheme: (setting: SchemeSetting) => void;
    useSystemScheme: () => Scheme;
    useUserScheme: () => UserScheme;
};
export {};
