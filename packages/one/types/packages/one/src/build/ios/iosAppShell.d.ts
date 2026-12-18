import type { OneNativeApp } from "../../../../one-bundler/src/projectOptions.js";
import type { NativeAppManifest } from "../../router/nativeHost.native.js";
type PlistValue = string | number | boolean | Date | PlistValue[] | Plist;
type Plist = {
    [key: string]: PlistValue;
};
export declare const DEFAULT_LAUNCH_SCREEN_WIDTH = 200;
export declare function iosLaunchScreenConfig(splash?: NonNullable<NativeAppManifest['splash']>): {
    width: number;
    cover: boolean;
    backgroundImage: boolean;
    backgroundColor: string;
    darkBackgroundColor: string;
} | null;
export declare function iosAppIconPreviews(app?: NativeAppManifest): {
    name: string | undefined;
    ios: string;
}[] | undefined;
export declare function writePlist(path: string, value: Plist, productName?: string): void;
export declare function simulatorEntitlementLinkFlags(output: string, bundleId: string, appGroups?: readonly string[], pushEnvironment?: 'development' | 'production'): string[];
export declare function iosAppGroups(app?: OneNativeApp): string[];
export declare function iosPushEnvironment(app?: NativeAppManifest): "development" | "production" | undefined;
export declare function validateIOSAppManifest(app: NativeAppManifest): void;
export declare function prepareIOSHeadlessServices(app: NativeAppManifest, output: string, binding?: 'swift' | 'objc'): {
    sources: string[];
    services: string[];
    intent?: undefined;
} | {
    sources: string[];
    services: string[];
    intent: {
        work: string;
        intentSource: string;
        protocolList: string;
        constValues: string;
        flags: string[];
    };
} | undefined;
export declare function prepareIOSWidgetSources(app: NativeAppManifest, output: string): {
    work: string;
    extensionSources: string[];
    hostSwift: string[];
} | undefined;
export declare function buildIOSAppIntentsMetadata({ bundle, sdk, sdkPath, deploymentTarget, intent, }: {
    bundle: string;
    sdk: string;
    sdkPath: string;
    deploymentTarget: string;
    intent: NonNullable<ReturnType<typeof prepareIOSHeadlessServices>>['intent'];
}): void;
export declare function buildIOSWidgetExtension({ app, bundle, sdk, sdkPath, deploymentTarget, sources, }: {
    app?: NativeAppManifest;
    bundle: string;
    sdk: string;
    sdkPath: string;
    deploymentTarget: string;
    sources: ReturnType<typeof prepareIOSWidgetSources>;
}): void;
export declare function buildIOSShareExtension({ app, bundle, output, root, sdk, sdkPath, deploymentTarget, }: {
    app?: OneNativeApp;
    bundle: string;
    output: string;
    root: string;
    sdk: string;
    sdkPath: string;
    deploymentTarget: string;
}): void;
export declare function writeIOSAppMetadata({ app, schemes, fontFiles, bundle, output, executable, sdk, deploymentTarget, react, devURL, moduleContract, assetInfo, launchScreen, embeddedProgram, images, }: {
    app?: OneNativeApp;
    schemes?: string[];
    fontFiles?: string[];
    bundle: string;
    output: string;
    executable: string;
    images?: readonly string[];
    sdk: 'iphoneos' | 'iphonesimulator';
    deploymentTarget: string;
    react: boolean;
    devURL: URL | null;
    moduleContract?: string;
    assetInfo?: Plist;
    launchScreen?: boolean;
    embeddedProgram?: string;
}): string | undefined;
export declare function installIOSAppFramework({ source, name, bundle, output, }: {
    source?: string;
    name: string;
    bundle: string;
    output: string;
}): void;
export declare function installIOSAppDeferredFrameworks(sources: string[], bundle: string, output: string): void;
export declare function compileIOSAppImageTool(output: string): string;
export declare function iosAppShellKey(app: NativeAppManifest | undefined, root: string): string;
export declare function buildIOSArtwork({ app, root, bundle, output, sdk, deploymentTarget, toolchainKey, imageTool, }: {
    app?: NativeAppManifest;
    root: string;
    bundle: string;
    output: string;
    sdk: 'iphoneos' | 'iphonesimulator';
    deploymentTarget: string;
    toolchainKey: string;
    imageTool?: string;
}): Promise<{
    assetInfo: Plist;
    launchScreen: boolean;
}>;
export declare function installIOSAppResources({ app, expoFonts, root, bundle, output, sdk, }: {
    app?: NativeAppManifest;
    expoFonts: string[];
    root: string;
    bundle: string;
    output: string;
    sdk: 'iphoneos' | 'iphonesimulator';
}): string[];
type IOSAppLink = {
    key: string;
    imageUUID: string;
};
export declare function iosAppDebugFiles(output: string, imageUUID: string): {
    maps: string;
    symbols: string;
};
export declare function hasIOSAppLink(bundle: string, output: string, binary: string, key: string): boolean;
export declare function signIOSApp({ bundle, output, binary, linkedBinary, link, entitlements, simulatorIdentity, }: {
    bundle: string;
    output: string;
    binary: string;
    linkedBinary?: string;
    link?: IOSAppLink;
    entitlements?: string;
    simulatorIdentity?: string;
}): void;
export {};
