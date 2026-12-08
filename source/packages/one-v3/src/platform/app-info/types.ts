// installed-binary identity. version is the user-visible marketing version,
// build the binary build (stringified on both platforms so display and
// comparison code stays platform-blind), applicationId the install identity
// (bundle id on ios, application id on android). a snapshot read once and
// frozen; null means unknown, never guessed.
export interface InstalledApp {
  /** user-visible version: CFBundleShortVersionString / versionName */
  readonly version: string | null
  /** binary build: CFBundleVersion / versionCode (stringified) */
  readonly build: string | null
  /** install identity: CFBundleIdentifier / applicationId */
  readonly applicationId: string | null
}

/**
 * The project's `app.meta` from one.config.ts. One's generated route types
 * extend it with the config's own meta type.
 */
export interface AppMeta {}

// the app block of one.config.ts, compiled into the bundle on every platform
export interface AppIdentity {
  /** display name: app.name */
  readonly name: string | null
  /** deep link scheme: app.scheme */
  readonly scheme: string | null
  /** app.url */
  readonly url: string | null
  /** app.meta, typed from the project's config */
  readonly meta: Readonly<AppMeta>
}

export interface AppInfo extends InstalledApp, AppIdentity {
  /** URL of the running mobile bundle, including the development server URL. */
  readonly bundleURL: string | null
}

export interface ReloadableAppInfo extends AppInfo {
  /** Reopen the app without changing its installed version. */
  reload(): void
}
