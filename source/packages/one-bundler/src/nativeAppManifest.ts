export type PlistValue =
  | string
  | number
  | boolean
  | PlistValue[]
  | { [key: string]: PlistValue }

// a home screen icon. ios 18 also draws dark and tinted appearances: dark
// keeps the source's transparency unless a backgroundColor is given, and
// tinted is flattened to grayscale for the system to tint. both default to the
// primary source, and take their own when the artwork differs.
export interface NativeAppIcon {
  source: string
  backgroundColor: string
  dark?: { source?: string; backgroundColor?: string }
  tinted?: { source?: string; backgroundColor?: string }
}

// a library's edit to one generated native file, run at the end of prebuild.
// file is a path suffix inside ios/ or android/ ("AppDelegate.swift",
// "MyApp/Info.plist") and must match exactly one generated file. patch returns the new contents; it
// must return its input unchanged when the edit is already there, and throw
// when its anchor text is missing so a template change fails the prebuild.
export interface NativeAppPatch {
  platform: 'ios' | 'android'
  file: string
  patch: (content: string) => string
}

const IOS_WIDGET_FAMILIES = [
  'systemSmall',
  'systemMedium',
  'systemLarge',
  'accessoryCircular',
  'accessoryRectangular',
  'accessoryInline',
] as const

type IosWidgetFamily = (typeof IOS_WIDGET_FAMILIES)[number]

export interface NativeAppManifest {
  name: string
  displayName?: string
  scheme?: string | string[]
  version?: string
  // the phone orientations the app supports, as expo's `orientation`:
  // portrait or landscape pairs, or all four for default. unset keeps the
  // template's portrait-only phone. the ipad list is never narrowed.
  orientation?: 'portrait' | 'landscape' | 'default'
  // light or dark locks the app's appearance; automatic, like unset, follows
  // the system. expo treats unset as light.
  userInterfaceStyle?: 'light' | 'dark' | 'automatic'
  icon?: NativeAppIcon
  // extra home screen icons selectable through One.AppIcon. keys are the
  // icon names passed to setIcon; each source is a square 1024px image.
  // prebuild turns them into ios icon sets and android launcher aliases.
  alternateIcons?: Record<string, NativeAppIcon>
  splash?: {
    source: string
    backgroundColor: string
    width?: number
    // contain (default) centers the artwork at width; cover fills the ios
    // launch screen with it, as expo's resizeMode does. android's system
    // splash shows the centered artwork either way.
    resizeMode?: 'contain' | 'cover'
    // a full-bleed image (a gradient, a texture) under the artwork on the ios
    // launch screen. android's system splash has only a color.
    backgroundImage?: string
    // what a dark-appearance launch shows, as expo's splash.dark: its own
    // background, and optionally its own artwork and background image.
    dark?: {
      source?: string
      backgroundColor: string
      backgroundImage?: string
    }
  }
  // project-relative .ttf or .otf files bundled into the binary, as the
  // expo-font plugin's `fonts`: ios lists them in UIAppFonts, android loads
  // them from assets/fonts. the family name is the file's own.
  fonts?: string[]
  imagePicker?: {
    // ios camera usage description shown at the system prompt. setting it
    // also declares the android camera permission; both are required for
    // One.ImagePicker.launchCamera.
    camera?: string
    // ios microphone usage description for camera video, whose recording
    // carries audio. required for launchCamera with videos on ios; android
    // needs nothing, since the camera app records.
    microphone?: string
  }
  // photos permissions for saving and browsing. ios prompts come from
  // these strings; android stamps the media read permissions from
  // readWrite and the add-only marker plus bounded write permission
  // from addOnly.
  photoLibrary?: {
    addOnly?: string
    readWrite?: string
  }
  // Contacts permission prompt for One.Contacts. android stamps the
  // contacts read and write permissions from usage.
  contacts?: {
    usage: string
  }
  // full EventKit access for calendar events and reminders. android
  // stamps the calendar read and write permissions from usage;
  // reminders stay unavailable there.
  calendar?: {
    usage?: string
    remindersUsage?: string
  }
  // core location prompt and opt-in background updates for one.ios.location.
  location?: {
    whenInUse: string
    // ios always prompt for region monitoring and background delivery
    // through One.Location.requestAlwaysPermission. without it the
    // always request rejects with E_LOCATION_MANIFEST.
    alwaysAndWhenInUse?: string
    background?: boolean
  }
  // microphone prompt and background playback for One.Audio. android
  // stamps RECORD_AUDIO from microphone and the media-playback
  // foreground service plus its marker from background.
  audio?: {
    microphone?: string
    background?: boolean
  }
  // usage descriptions for One.Speech dictation, shown at the ios speech
  // recognition and microphone prompts. setting them also declares the
  // android RECORD_AUDIO permission.
  speech?: {
    recognition: string
    microphone: string
  }
  // system brightness writes for One.Brightness on android. setting it
  // stamps the WRITE_SETTINGS permission; without it setSystem and
  // setSystemMode reject with E_BRIGHTNESS_PERMISSIONS.
  brightness?: boolean
  // motion prompt for One.Pedometer step counting. ios stamps
  // NSMotionUsageDescription from usage (the barometer reads it too);
  // android stamps the activity-recognition permission. without it
  // requestPermissions rejects with E_PEDOMETER_MANIFEST.
  pedometer?: {
    usage: string
  }
  // present when the app uses local notifications. prebuild stamps the
  // android notification permissions and receiver plus the ios delegate gate.
  // push opts into remote push: the fcm source set and the aps-environment
  // entitlement. without it firebase stays out of the app entirely.
  notifications?: {
    push?: boolean
    // the push entitlement's apns environment, development by default. a
    // build signed for testflight or the app store sends through production.
    apsEnvironment?: 'development' | 'production'
  }
  // UI.PictureInPicture: stamps the ios audio background mode (pip opens
  // only for a playback session) and android's supportsPictureInPicture.
  pictureInPicture?: boolean
  // One.Updates over-the-air updates. prebuild points the release bundle at
  // the launcher, stamps the url and runtime version into the binary, and
  // writes the embedded manifest beside the release bundle. without url the
  // build launches its embedded bundle with updates disabled.
  patches?: NativeAppPatch[]
  updates?: {
    url?: string
    runtimeVersion: string
  }
  ios?: {
    bundleId: string
    buildNumber?: string
    tablet?: boolean
    deploymentTarget?: string
    screensGamma?: boolean
    useFrameworks?: 'static' | 'dynamic'
    ccache?: boolean
    // 'bun' runs release builds on bun's ahead-of-time compiled javascript
    // instead of hermes; debug builds stay on hermes. pod install downloads
    // the engine from an onejs/bun-engine release.
    engine?: 'hermes' | 'bun'
    // turns on react native's view culling: views outside a scroll view's
    // visible area stay unmounted instead of being mounted and clipped.
    viewCulling?: boolean
    usesNonExemptEncryption?: boolean
    appTransportSecurity?: Record<string, PlistValue>
    // the tint the system gives the app's controls, tab selection and text
    // cursor, as xcode's AccentColor asset; js reads PlatformColor('AccentColor').
    accentColor?: {
      light: string
      dark?: string
    }
    // a checked-in folder in xcode's asset catalog format (imagesets,
    // colorsets, symbolsets with their Contents.json) whose entries prebuild
    // merges into the generated Images.xcassets, as UIImage(named:) finds them.
    assetCatalog?: string
    // system prompt text for Face ID through One.LocalAuthentication.
    faceIdUsageDescription?: string
    // exposes the app's Documents in the Files app and document pickers.
    fileSharing?: boolean
    // universal links and shared web credentials, as entitlement entries
    // such as `applinks:example.com`.
    associatedDomains?: string[]
    // the sign in with apple entitlement, for iOS.AppleAuthentication.
    usesAppleSignIn?: boolean
    // a firebase GoogleService-Info.plist, bundled into the app as expo's
    // ios.googleServicesFile does.
    googleServicesFile?: string
    // project-relative files and folders copied into the main bundle by name, such as
    // named notification sounds or <lang>.lproj folders of localized InfoPlist.strings.
    resources?: string[]
    // Info.plist and entitlement keys native.app does not model (a tracking
    // prompt, an sdk's key). a key native.app or the template already writes
    // is rejected: set it through its field instead.
    infoPlist?: Record<string, PlistValue>
    entitlements?: Record<string, PlistValue>
    widgets?: {
      appGroup: string
      kind: string
      displayName: string
      description: string
      pushNotifications?: boolean
      // an empty list generates a Live Activity without a timeline widget.
      families?: IosWidgetFamily[]
    }
    // launch handlers for One.BackgroundTasks. define the matching JS
    // handlers in the native setupFile so a background-only launch can run.
    backgroundTasks?: {
      refresh?: string[]
      processing?: string[]
    }
    // statically compiled App Intents for One.AppIntents. handlers live
    // in the native setupFile so Shortcuts can start the app in the background.
    appIntents?: {
      // swift packages of the app whose sources define their own AppIntent,
      // AppEntity, EntityQuery or AppShortcutsProvider types. each entry is the
      // directory holding a Package.swift, relative to the project. the build
      // extracts their App Intents metadata and trains their shortcut phrases.
      // iOS reads one AppShortcutsProvider per app: when a package here has
      // one, the build generates none, and an action below cannot declare
      // shortcut phrases.
      swiftPackages?: string[]
      // identifiers the app's own Swift sends to JavaScript with
      // OneAppIntents.dispatch. they generate no action and no provider;
      // define a handler for each with One.AppIntents.defineAction.
      identifiers?: string[]
      actions?: Array<{
        id: string
        title: string
        description?: string
        textParameterTitle?: string
        // an action without phrases still appears in the Shortcuts app
        shortcutPhrase?: string
        shortcutPhrases?: string[]
        systemImageName?: string
        openAppWhenRun?: boolean
        // false finishes the action without showing its result as a dialog.
        // the result is still the action's output in the Shortcuts app.
        resultDialog?: boolean
      }>
    }
  }
  android?: {
    applicationId: string
    engine?: 'hermes' | 'bun'
    versionCode?: number
    minSdk?: number
    // the android 8+ launcher icon. foreground is a 108dp square image whose
    // artwork sits inside the central 66dp the launcher mask keeps; the
    // background is an image or a color (white when neither is set, as expo);
    // monochrome is the android 13 themed icon.
    adaptiveIcon?: {
      foreground: string
      background?: string
      backgroundColor?: string
      monochrome?: string
    }
    targetSdk?: number
    compileSdk?: number
    // release builds run R8, as expo-build-properties' minify; shrinkResources
    // also drops unused resources and needs minify. proguardRules are appended
    // to the app's proguard-rules.pro.
    minify?: boolean
    shrinkResources?: boolean
    proguardRules?: string
    // extra manifest permissions: a bare name means android.permission.<name>.
    // blocked ones are removed even when a library's manifest merges them in.
    permissions?: string[]
    blockedPermissions?: string[]
    // a firebase google-services.json; prebuild applies the google-services
    // gradle plugin, as expo's android.googleServicesFile does.
    googleServicesFile?: string
    // verified https app links routed to the app (android:autoVerify).
    appLinks?: Array<{ host: string; pathPrefix?: string }>
    // the app's own google maps platform key, stamped as the
    // com.google.android.geo.API_KEY meta-data. UI.Map draws with the maps
    // sdk and MapServices.directions calls the routes api on it; without it
    // both report unavailable.
    googleMapsApiKey?: string
    // the google cloud project number play integrity tokens are issued for.
    // DeviceAttestation.generateDeviceToken returns a play integrity token
    // with it; without it deviceCheck reads unavailable.
    cloudProjectNumber?: string
  }
}
