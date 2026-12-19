export type PlistValue = string | number | boolean | PlistValue[] | {
    [key: string]: PlistValue;
};
export interface NativeAppIcon {
    source: string;
    backgroundColor: string;
    dark?: {
        source?: string;
        backgroundColor?: string;
    };
    tinted?: {
        source?: string;
        backgroundColor?: string;
    };
}
export interface NativeAppPatch {
    platform: 'ios' | 'android';
    file: string;
    patch: (content: string) => string;
}
declare const IOS_WIDGET_FAMILIES: readonly ['systemSmall', 'systemMedium', 'systemLarge', 'accessoryCircular', 'accessoryRectangular', 'accessoryInline'];
type IosWidgetFamily = (typeof IOS_WIDGET_FAMILIES)[number];
export interface NativeAppManifest {
    name: string;
    displayName?: string;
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
    patches?: NativeAppPatch[];
    updates?: {
        url?: string;
        runtimeVersion: string;
    };
    ios?: {
        bundleId: string;
        buildNumber?: string;
        tablet?: boolean;
        deploymentTarget?: string;
        screensGamma?: boolean;
        useFrameworks?: 'static' | 'dynamic';
        ccache?: boolean;
        engine?: 'hermes' | 'bun';
        viewCulling?: boolean;
        usesNonExemptEncryption?: boolean;
        appTransportSecurity?: Record<string, PlistValue>;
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
        infoPlist?: Record<string, PlistValue>;
        entitlements?: Record<string, PlistValue>;
        widgets?: {
            appGroup: string;
            kind: string;
            displayName: string;
            description: string;
            pushNotifications?: boolean;
            families?: IosWidgetFamily[];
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
    };
    android?: {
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
    };
}
export {};
