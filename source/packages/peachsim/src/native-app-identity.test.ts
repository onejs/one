import { expect, test } from 'bun:test'
import {
  extractNativeAppIdentityFromFiles,
  type NativeAppIdentityFiles,
} from './native-app-identity'
import { parsePlistSource } from './plist'

const pbxproj = `// !$*UTF8*$!
{
  archiveVersion = 1;
  classes = {
  };
  objectVersion = 77;
  objects = {
    PROJECT = {
      isa = PBXProject;
      buildConfigurationList = PROJECT_CONFIGURATIONS;
      mainGroup = MAIN_GROUP;
      projectDirPath = "";
      targets = (
        TARGET,
      );
    };
    MAIN_GROUP = {
      isa = PBXGroup;
      children = (
        APP_FOLDER,
      );
      sourceTree = "<group>";
    };
    APP_FOLDER = {
      isa = PBXFileSystemSynchronizedRootGroup;
      path = Tide;
      sourceTree = "<group>";
    };
    TARGET = {
      isa = PBXNativeTarget;
      buildConfigurationList = TARGET_CONFIGURATIONS;
      buildPhases = (
      );
      fileSystemSynchronizedGroups = (
        APP_FOLDER,
      );
      name = Tide;
      productType = "com.apple.product-type.application";
    };
    PROJECT_CONFIGURATIONS = {
      isa = XCConfigurationList;
      buildConfigurations = (
        PROJECT_RELEASE,
      );
    };
    PROJECT_RELEASE = {
      isa = XCBuildConfiguration;
      buildSettings = {
        MARKETING_VERSION = 1.2.0;
      };
      name = Release;
    };
    TARGET_CONFIGURATIONS = {
      isa = XCConfigurationList;
      buildConfigurations = (
        TARGET_RELEASE,
      );
    };
    TARGET_RELEASE = {
      isa = XCBuildConfiguration;
      buildSettings = {
        ASSETCATALOG_COMPILER_APPICON_NAME = AppIcon;
        CURRENT_PROJECT_VERSION = 7;
        INFOPLIST_FILE = Tide/Info.plist;
        PRODUCT_BUNDLE_IDENTIFIER = dev.example.tide;
        PRODUCT_NAME = "$(TARGET_NAME)";
      };
      name = Release;
    };
  };
  rootObject = PROJECT;
}
`

function plist(entries: string) {
  return `<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0">
<dict>
${entries}
</dict>
</plist>
`
}

const iosProject: NativeAppIdentityFiles = {
  'ios/Tide.xcodeproj/project.pbxproj': pbxproj,
  'ios/Tide/Info.plist': plist(`  <key>CFBundleIdentifier</key>
  <string>$(PRODUCT_BUNDLE_IDENTIFIER)</string>
  <key>CFBundleShortVersionString</key>
  <string>$(MARKETING_VERSION)</string>
  <key>CFBundleVersion</key>
  <string>$(CURRENT_PROJECT_VERSION)</string>
  <key>CFBundleDisplayName</key>
  <string>Tide Keep</string>`),
  'ios/Tide/AppDelegate.swift':
    'factory.startReactNative(withModuleName: "TideKeep", in: window)\n',
  'ios/Tide/GoogleService-Info.plist': plist(`  <key>CLIENT_ID</key>
  <string>client.apps.googleusercontent.com</string>`),
  'ios/Tide/Assets.xcassets/AppIcon.appiconset/Contents.json': JSON.stringify({
    images: [{ filename: 'icon-60@2x.png', idiom: 'iphone', scale: '2x', size: '60x60' }],
  }),
  'ios/Tide/Assets.xcassets/AppIcon.appiconset/icon-60@2x.png': '',
  'ios/Pods/Pod/AppDelegate.swift': 'startReactNative(withModuleName: "PodDemo")\n',
}

const androidManifest =
  'android/app/build/intermediates/merged_manifests/release/processReleaseManifest/AndroidManifest.xml'
const androidValues =
  'android/app/build/intermediates/incremental/release/mergeReleaseResources/merged.dir'

function androidProject(qualified: boolean): NativeAppIdentityFiles {
  return {
    [androidManifest]: `<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="dev.example.tide" android:versionCode="7" android:versionName="1.2.0">
  <uses-permission android:name="android.permission.INTERNET" />
  <application android:label="@string/app_name" />
</manifest>
`,
    [`${androidValues}/values/values.xml`]: `<?xml version="1.0" encoding="utf-8"?>
<resources>
  <string name="app_name">Tide Keep</string>
</resources>
`,
    ...(qualified
      ? {
          [`${androidValues}/values-fr/values-fr.xml`]: `<?xml version="1.0" encoding="utf-8"?>
<resources>
  <string name="app_name">Garde des Marées</string>
</resources>
`,
        }
      : {}),
  }
}

// the same project as a Windows checkout's walk names it
function windowsFiles(files: NativeAppIdentityFiles): NativeAppIdentityFiles {
  return Object.fromEntries(
    Object.entries(files).map(([file, text]) => [file.replaceAll('/', '\\'), text]),
  )
}

const resourceUri = (file: string) => `asset:${file}`

function iosIdentity(files: NativeAppIdentityFiles) {
  return extractNativeAppIdentityFromFiles(
    files,
    'ios',
    parsePlistSource,
    undefined,
    resourceUri,
  )
}

test('an iOS project read from a Windows checkout has the identity it has on POSIX', () => {
  const posix = iosIdentity(iosProject)
  expect(posix).toMatchObject({
    applicationName: 'Tide Keep',
    bundleIdentifier: 'dev.example.tide',
    appVersion: '1.2.0',
    buildVersion: '7',
    bundleName: 'Tide',
    rootModuleName: 'TideKeep',
    googleSignIn: {
      clientIds: { 'GoogleService-Info': 'client.apps.googleusercontent.com' },
    },
    appIconArtwork: {
      primary: [
        {
          uri: 'asset:ios/Tide/Assets.xcassets/AppIcon.appiconset/icon-60@2x.png',
          scale: 2,
        },
      ],
      alternates: {},
    },
  })
  expect(iosIdentity(windowsFiles(iosProject))).toEqual(posix)
})

test('an Android merger output read from a Windows checkout has its POSIX identity', () => {
  const posix = extractNativeAppIdentityFromFiles(
    androidProject(false),
    'android',
    parsePlistSource,
  )
  expect(posix).toMatchObject({
    applicationName: 'Tide Keep',
    bundleIdentifier: 'dev.example.tide',
    buildVersion: '7',
    androidManifestPermissions: [
      { name: 'android.permission.INTERNET', minSdkVersion: 1 },
    ],
  })
  expect(
    extractNativeAppIdentityFromFiles(
      windowsFiles(androidProject(false)),
      'android',
      parsePlistSource,
    ),
  ).toEqual(posix)
  expect(
    extractNativeAppIdentityFromFiles(
      windowsFiles(androidProject(false)),
      'android',
      parsePlistSource,
      undefined,
      undefined,
      androidManifest.replaceAll('/', '\\'),
    ),
  ).toEqual(posix)
})

test('a qualified label override in a Windows checkout leaves the label unresolved', () => {
  const identity = extractNativeAppIdentityFromFiles(
    windowsFiles(androidProject(true)),
    'android',
    parsePlistSource,
  )
  expect(identity).toMatchObject({ bundleIdentifier: 'dev.example.tide' })
  expect(identity?.applicationName).toBeNull()
})

test('reading a project leaves its files as they were and gives the same identity again', () => {
  const files = windowsFiles(iosProject)
  const before = structuredClone(files)
  const first = iosIdentity(files)
  expect(iosIdentity(files)).toEqual(first)
  expect(files).toEqual(before)
})
