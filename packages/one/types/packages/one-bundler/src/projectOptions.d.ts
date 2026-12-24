import { type ProjectRoutes } from "../../one-route-manifest/src/project.js";
import type { environmentGuard } from "./environmentGuard.js";
import type { NativeAppIcon, NativeAppManifest } from "./nativeAppManifest.js";
import type { SitemapOptions } from "./sitemap.js";
import type { CompilerPlugin } from "./types.js";
import type { BunPlugin } from "./userBunPlugins.js";
import type { WebServerBuild } from "./webServerContract.js";
import type { RenderMode } from "../../one-route-manifest/src/manifest.js";
export type { NativeAppManifest } from "./nativeAppManifest.js";
type Platform = 'web' | 'native';
type CompilerEnvironment = 'ios' | 'android' | 'macos' | 'linux' | 'windows' | 'client' | 'ssr';
type CompilerFilter = boolean | RegExp | ((id: string, env: CompilerEnvironment) => boolean);
type DeployTarget = 'node' | 'vercel' | 'cloudflare';
type Pem = string | Uint8Array;
type Key = Pem | {
    pem: Pem;
    passphrase?: string;
} | {
    export(options: {
        type: 'pkcs8';
        format: 'pem';
    }): Pem;
};
type ServerOptions = {
    key?: Pem | Key[];
    cert?: Pem | Pem[];
    ca?: Pem | Pem[];
    passphrase?: string;
    requestCert?: boolean;
    rejectUnauthorized?: boolean;
    ciphers?: string;
    secureOptions?: number;
};
export type WarmRouteSnapshot = {
    name: string;
    params?: Record<string, unknown>;
    path?: string;
    state?: WarmNavigationSnapshot;
};
export type WarmNavigationSnapshot = {
    index?: number;
    type?: string;
    routes: WarmRouteSnapshot[];
};
export type WarmStartOptions = {
    enabled?: boolean;
    schemaVersion?: number;
    maxAgeMs?: number;
    restoreRoute?: boolean;
    restoreWebRoute?: boolean;
    preloadRoutes?: boolean;
    includeRoutes?: string[];
    excludeRoutes?: string[];
    alignRoute?: (saved: {
        pathname: string;
        state: WarmNavigationSnapshot;
    }) => boolean | string | WarmNavigationSnapshot | null | undefined;
};
export type WebAppFlags = {
    warmStart?: boolean | WarmStartOptions;
};
export interface OneIOSShareExtension {
    appGroup: string;
    displayName?: string;
    sources: readonly string[];
    principalClass: string;
    accepts: {
        text?: boolean;
        webURLs?: number;
        images?: number;
        videos?: number;
        files?: number;
    };
}
export type OneIOSAppOptions = NonNullable<NativeAppManifest['ios']> & {
    diagnostics?: boolean;
    shareExtension?: OneIOSShareExtension;
    teamId?: string;
};
export type OneAndroidAppOptions = NonNullable<NativeAppManifest['android']> & {
    languageModel?: boolean;
    playBillingPublicKey?: string;
};
export type OneNativeApp = NativeAppManifest & {
    android?: OneAndroidAppOptions;
    ios?: OneIOSAppOptions;
};
export type OneNativeAppOptions = Omit<OneNativeApp, 'name' | 'displayName' | 'scheme' | 'version' | 'icon'>;
export type AppMetaValue = string | number | boolean | null | readonly AppMetaValue[] | {
    readonly [key: string]: AppMetaValue;
};
export interface OneAppOptions {
    name: string;
    scheme?: string;
    url?: string;
    version?: string;
    icon?: string | NativeAppIcon;
    meta?: {
        readonly [key: string]: AppMetaValue;
    };
}
export interface OneAndroidModulesOptions {
    sources: readonly string[];
    dependencies?: readonly string[];
}
export interface OneProjectOptions {
    app?: OneAppOptions;
    routesDirectory?: string;
    alias?: Partial<Record<Platform | CompilerEnvironment | 'macos' | 'linux', Record<string, string>>>;
    router?: {
        root?: string;
        ignoredRouteFiles?: readonly string[];
        linking?: {
            scheme?: string | string[];
            prefixes?: string[];
        };
        restore?: boolean;
        experimental?: {
            typedRoutesGeneration?: false | 'type' | 'runtime';
        };
    };
    setupFile?: string | Partial<Record<'client' | 'server' | 'native' | 'ios' | 'android' | 'macos' | 'linux' | 'windows', string>>;
    config?: {
        tsConfigPaths?: boolean | {
            ignoreConfigErrors?: boolean;
        };
    };
    style?: {
        media: Record<string, string>;
    };
    typegpu?: boolean;
    react?: {
        compiler?: CompilerFilter | Platform | Partial<Record<Platform, CompilerFilter>>;
    };
    native?: false | {
        key?: string;
        app?: OneNativeAppOptions;
        css?: boolean;
        reactNative?: boolean;
        androidModules?: OneAndroidModulesOptions;
        rootWrapper?: string;
        public?: boolean | string[];
    };
    web?: {
        renderer?: 'dom' | 'canvas' | (string & {});
        plugins?: {
            client?: readonly CompilerPlugin[];
            server?: readonly CompilerPlugin[];
        };
        defaultRenderMode?: RenderMode;
        redirects?: WebServerBuild['redirects'];
        deploy?: DeployTarget | {
            target: DeployTarget;
            url?: string;
        };
        inlineLayoutCSS?: boolean;
        linkPrefetch?: false | 'hover' | 'viewport' | 'intent';
        hydrate?: 'load' | 'paint' | 'intent';
        skewProtection?: boolean | 'proactive';
        sitemap?: boolean | SitemapOptions;
    };
    devtools?: boolean | {
        inspector?: boolean;
        editor?: string;
        seoPreview?: boolean;
        plugins?: string[];
    };
    server?: {
        host?: string;
        port?: number;
        https?: ServerOptions;
    };
    ssr?: {
        external?: readonly string[];
    };
    bun?: {
        conditions?: string[];
        plugins?: readonly BunPlugin[];
    };
    data?: {
        schema?: string;
        migrations?: string;
    };
    skipEnv?: boolean;
    build?: {
        concurrency?: number;
        workers?: boolean;
        securityScan?: boolean | 'warn' | 'error' | {
            level?: 'warn' | 'error';
            safePatterns?: (string | RegExp)[];
        };
    };
    environmentGuards?: Parameters<typeof environmentGuard>[0];
    nativeCompiler?: {
        define?: Record<string, string>;
        iosNitroModules?: readonly (string | {
            path: string;
            debug?: boolean;
            swiftPackage?: 'posthog-ios';
        })[];
        plugins?: readonly CompilerPlugin[];
    };
}
export type LoadedOneProjectOptions = Omit<OneProjectOptions, 'native'> & {
    native: false | (Omit<Exclude<OneProjectOptions['native'], false | undefined>, 'app'> & {
        app?: OneNativeApp;
        css: boolean;
        reactNative: boolean;
        public: boolean | string[];
    });
};
export declare function resolveNativeApp(app: OneAppOptions | undefined, native: OneNativeAppOptions | undefined): OneNativeApp | undefined;
export declare function resolveAppleApp(root: string, app: OneNativeApp | undefined): {
    scheme?: string | string[];
    version?: string;
    orientation?: 'portrait' | 'landscape' | 'default';
    userInterfaceStyle?: 'light' | 'dark' | 'automatic';
    icon?: NativeAppIcon;
    alternateIcons?: Record<string, NativeAppIcon>;
    splash?: {
        source: string;
        backgroundColor: string;
        width?: number;
        resizeMode?: 'contain' | 'cover';
        backgroundImage?: string;
        dark?: {
            source?: string;
            backgroundColor: string;
            backgroundImage?: string;
        };
    };
    fonts?: string[];
    imagePicker?: {
        camera?: string;
        microphone?: string;
    };
    photoLibrary?: {
        addOnly?: string;
        readWrite?: string;
    };
    contacts?: {
        usage: string;
    };
    calendar?: {
        usage?: string;
        remindersUsage?: string;
    };
    location?: {
        whenInUse: string;
        alwaysAndWhenInUse?: string;
        background?: boolean;
    };
    audio?: {
        microphone?: string;
        background?: boolean;
    };
    speech?: {
        recognition: string;
        microphone: string;
    };
    brightness?: boolean;
    pedometer?: {
        usage: string;
    };
    notifications?: {
        push?: boolean;
        apsEnvironment?: 'development' | 'production';
    };
    pictureInPicture?: boolean;
    patches?: import("./nativeAppManifest.js").NativeAppPatch[];
    updates?: {
        url?: string;
        runtimeVersion: string;
    };
    android?: ({
        applicationId: string;
        engine?: 'hermes' | 'bun';
        versionCode?: number;
        minSdk?: number;
        adaptiveIcon?: {
            foreground: string;
            background?: string;
            backgroundColor?: string;
            monochrome?: string;
        };
        targetSdk?: number;
        compileSdk?: number;
        minify?: boolean;
        shrinkResources?: boolean;
        proguardRules?: string;
        permissions?: string[];
        blockedPermissions?: string[];
        googleServicesFile?: string;
        appLinks?: Array<{
            host: string;
            pathPrefix?: string;
        }>;
        googleMapsApiKey?: string;
        cloudProjectNumber?: string;
    } & {
        languageModel?: boolean;
        playBillingPublicKey?: string;
    }) | undefined;
    name: string;
    displayName: string;
    ios: {
        buildNumber?: string;
        tablet?: boolean;
        deploymentTarget?: string;
        screensGamma?: boolean;
        useFrameworks?: 'static' | 'dynamic';
        ccache?: boolean;
        engine?: 'hermes' | 'bun';
        viewCulling?: boolean;
        usesNonExemptEncryption?: boolean;
        appTransportSecurity?: Record<string, import("./nativeAppManifest.js").PlistValue>;
        accentColor?: {
            light: string;
            dark?: string;
        };
        assetCatalog?: string;
        faceIdUsageDescription?: string;
        fileSharing?: boolean;
        associatedDomains?: string[];
        usesAppleSignIn?: boolean;
        googleServicesFile?: string;
        resources?: string[];
        infoPlist?: Record<string, import("./nativeAppManifest.js").PlistValue>;
        entitlements?: Record<string, import("./nativeAppManifest.js").PlistValue>;
        widgets?: {
            appGroup: string;
            kind: string;
            displayName: string;
            description: string;
            pushNotifications?: boolean;
            families?: ("accessoryCircular" | "accessoryInline" | "accessoryRectangular" | "systemLarge" | "systemMedium" | "systemSmall")[];
        };
        backgroundTasks?: {
            refresh?: string[];
            processing?: string[];
        };
        swiftPackages?: string[];
        appIntents?: {
            actions?: Array<{
                id: string;
                title?: string;
                description?: string;
                textParameterTitle?: string;
                shortcutPhrase?: string;
                shortcutPhrases?: string[];
                systemImageName?: string;
                openAppWhenRun?: boolean;
                resultDialog?: boolean;
            }>;
        };
        diagnostics?: boolean;
        shareExtension?: OneIOSShareExtension;
        teamId?: string;
        bundleId: string;
    };
};
export declare function appEnvironment(app: OneAppOptions | undefined): Record<string, string>;
export declare function webRendering(oneOptions: OneProjectOptions, options: {
    renderer?: string;
    clientPlugins?: readonly CompilerPlugin[];
    serverPlugins?: readonly CompilerPlugin[];
}): {
    renderer: string | undefined;
    clientPlugins: CompilerPlugin[];
    serverPlugins: CompilerPlugin[];
};
export declare function loadOneOptions(root: string): Promise<LoadedOneProjectOptions>;
export declare function loadProjectRoutes(root: string, options: OneProjectOptions, override?: string): Promise<ProjectRoutes>;
export declare function nativePublicFiles(root: string, include: boolean | readonly string[]): {
    path: string;
    file: string;
    size: number;
}[];
export declare function nativePublicWarning(files: readonly {
    path: string;
    size: number;
}[]): string | undefined;
