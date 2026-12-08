export interface InstalledApp {
    readonly version: string | null;
    readonly build: string | null;
    readonly applicationId: string | null;
}
export interface AppMeta {
}
export interface AppIdentity {
    readonly name: string | null;
    readonly scheme: string | null;
    readonly url: string | null;
    readonly meta: Readonly<AppMeta>;
}
export interface AppInfo extends InstalledApp, AppIdentity {
    readonly bundleURL: string | null;
}
export interface ReloadableAppInfo extends AppInfo {
    reload(): void;
}
