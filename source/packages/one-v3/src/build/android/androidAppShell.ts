import { copyFileSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { basename, dirname, extname, join, resolve } from 'node:path'
import { frameworkFile } from '@one/bundler/framework-files'
import type { OneNativeApp } from '@one/bundler/project-options'
import type { NativeAppManifest } from 'one/native'

const androidNamespace = 'http://schemas.android.com/apk/res/android'
const launcherFilter = `<intent-filter>
        <action android:name="android.intent.action.MAIN" />
        <category android:name="android.intent.category.LAUNCHER" />
      </intent-filter>`

function alternateIcons(app: NativeAppManifest) {
  return Object.entries(app.alternateIcons ?? {}).map(([name, icon]) => ({
    name,
    source: icon.source,
    resource: `one_icon_alternate_${name.toLowerCase()}`,
  }))
}

export function androidAppIconPreviews(app?: NativeAppManifest) {
  if (!app?.android || !app.icon) return
  const alternates = alternateIcons(app)
  if (alternates.length === 0) return
  const resources = `android.resource://${app.android.applicationId}/`
  return [
    {
      android:
        resources +
        (app.android.adaptiveIcon ? 'drawable/one_icon_preview' : 'mipmap/one_icon'),
    },
    ...alternates.map(({ name, resource }) => ({
      name,
      android: resources + 'mipmap/' + resource,
    })),
  ]
}

function xml(value: string) {
  return value
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;')
    .replaceAll("'", '&apos;')
}

function write(path: string, value: string) {
  mkdirSync(dirname(path), { recursive: true })
  writeFileSync(path, value + '\n')
}

export function androidPushConfig(app: NativeAppManifest) {
  return app.notifications?.push ? app.android?.googleServicesFile : undefined
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return value !== null && typeof value === 'object' && !Array.isArray(value)
}

function record(value: unknown): Record<string, unknown> {
  return isRecord(value) ? value : {}
}

function writeFirebaseResources(resources: string, path: string, applicationId: string) {
  const config = record(JSON.parse(readFileSync(path, 'utf8')))
  const project = record(config.project_info)
  const clients = Array.isArray(config.client) ? config.client.map(record) : []
  const client = clients.find(
    (candidate) =>
      record(record(candidate.client_info).android_client_info).package_name ===
      applicationId,
  )
  if (!client)
    throw new Error(`Android Firebase configuration has no client for ${applicationId}`)
  const keys = Array.isArray(client.api_key) ? client.api_key.map(record) : []
  const fields = {
    google_app_id: record(client.client_info).mobilesdk_app_id,
    gcm_defaultSenderId: project.project_number,
    google_api_key: keys[0]?.current_key,
    project_id: project.project_id,
  }
  const strings = Object.entries(fields).map(([name, value]) => {
    if (typeof value !== 'string' || !value)
      throw new Error(`Android Firebase configuration is missing ${name}`)
    return `<string name="${name}" translatable="false">${xml(JSON.stringify(value))}</string>`
  })
  write(
    join(resources, 'values/one_firebase.xml'),
    `<resources>${strings.join('')}</resources>`,
  )
}

function intentFilter(data: string, verify = false) {
  return `<intent-filter${verify ? ' android:autoVerify="true"' : ''}>
  <action android:name="android.intent.action.VIEW" />
  <category android:name="android.intent.category.DEFAULT" />
  <category android:name="android.intent.category.BROWSABLE" />
  <data ${data} />
</intent-filter>`
}

function androidPermissions(app: NativeAppManifest) {
  const permission = (name: string) =>
    name.includes('.') ? name : `android.permission.${name}`
  const permissions = new Map<string, number | undefined>()
  const add = (name: string, maxSdk?: number) => permissions.set(permission(name), maxSdk)
  add('INTERNET')
  add('USE_BIOMETRIC')
  add('DETECT_SCREEN_CAPTURE')
  add('DETECT_SCREEN_RECORDING')
  if (app.imagePicker?.camera !== undefined) add('CAMERA')
  if (app.speech || app.audio?.microphone !== undefined) add('RECORD_AUDIO')
  if (app.photoLibrary?.readWrite !== undefined) {
    add('READ_EXTERNAL_STORAGE', 32)
    add('READ_MEDIA_IMAGES')
    add('READ_MEDIA_VIDEO')
  }
  if (app.photoLibrary?.addOnly !== undefined) add('WRITE_EXTERNAL_STORAGE', 28)
  if (app.contacts) {
    add('READ_CONTACTS')
    add('WRITE_CONTACTS')
  }
  if (app.calendar?.usage !== undefined) {
    add('READ_CALENDAR')
    add('WRITE_CALENDAR')
  }
  if (app.location) {
    add('ACCESS_COARSE_LOCATION')
    add('ACCESS_FINE_LOCATION')
    if (app.location.background) {
      add('ACCESS_BACKGROUND_LOCATION')
      add('FOREGROUND_SERVICE')
      add('FOREGROUND_SERVICE_LOCATION')
    }
  }
  if (app.audio?.background) {
    add('FOREGROUND_SERVICE')
    add('FOREGROUND_SERVICE_MEDIA_PLAYBACK')
  }
  if (app.brightness === true) add('WRITE_SETTINGS')
  if (app.pedometer) add('ACTIVITY_RECOGNITION')
  if (app.notifications || app.calendar?.remindersUsage !== undefined) {
    add('POST_NOTIFICATIONS')
    add('RECEIVE_BOOT_COMPLETED')
  }
  for (const name of app.android?.permissions ?? []) add(name)
  const blocked = [...new Set((app.android?.blockedPermissions ?? []).map(permission))]
  for (const name of blocked) permissions.delete(name)
  return [
    ...[...permissions].map(
      ([name, max]) =>
        `<uses-permission android:name="${xml(name)}"${max === undefined ? '' : ` android:maxSdkVersion="${max}"`} />`,
    ),
    ...blocked.flatMap((name) =>
      ['uses-permission', 'uses-permission-sdk-23'].map(
        (tag) => `<${tag} android:name="${xml(name)}" tools:node="remove" />`,
      ),
    ),
  ]
}

export function writeAndroidAppShell(
  app: OneNativeApp,
  root: string,
  output: string,
  activity: string,
  extractNativeLibs: boolean,
) {
  const android = app.android
  const packageName = /^[a-z][a-z0-9_]*(\.[a-z][a-z0-9_]*)+$/i
  if (!android || !packageName.test(android.applicationId))
    throw new Error('native.app.android.applicationId must be an Android package name')
  if (!packageName.test(activity))
    throw new Error('Android activity must be a qualified Java class name')
  const minSdk = android.minSdk ?? 31
  const compileSdk = android.compileSdk ?? 37
  const targetSdk = android.targetSdk ?? compileSdk
  const versionCode = android.versionCode ?? 1
  if (
    ![minSdk, targetSdk, compileSdk, versionCode].every(
      (value) => Number.isSafeInteger(value) && value > 0,
    )
  )
    throw new Error('Android SDK versions and versionCode must be positive integers')
  if (minSdk > targetSdk || targetSdk > compileSdk)
    throw new Error('Android SDK versions must be ordered minSdk, targetSdk, compileSdk')
  // block-flow text draws its glyphs with Canvas.drawGlyphs (API 31)
  if (minSdk < 31) throw new Error('native.app.android.minSdk must be 31 or higher')

  const resources = join(output, 'res')
  const assets = join(output, 'assets')
  mkdirSync(assets, { recursive: true })
  const strings = xml(JSON.stringify(app.displayName ?? app.name))
  write(
    join(resources, 'values/strings.xml'),
    `<resources><string name="one_app_name">${strings}</string></resources>`,
  )
  const firebase = activity === 'dev.peach.core.PeachActivity' && androidPushConfig(app)
  if (firebase)
    writeFirebaseResources(resources, resolve(root, firebase), android.applicationId)
  for (const font of app.fonts ?? []) {
    const dest = join(assets, 'fonts', basename(font))
    mkdirSync(dirname(dest), { recursive: true })
    copyFileSync(resolve(root, font), dest)
  }

  const image = (kind: 'mipmap' | 'drawable', name: string, source: string) => {
    const file = join(resources, `${kind}-nodpi`, name + extname(source).toLowerCase())
    mkdirSync(dirname(file), { recursive: true })
    copyFileSync(resolve(root, source), file)
    return `@${kind}/${name}`
  }
  let icon = app.icon && image('mipmap', 'one_icon', app.icon.source)
  // an app without its own icon shows the One ball, filling the launcher's mask
  const adaptive =
    android.adaptiveIcon ??
    (app.icon
      ? undefined
      : { foreground: frameworkFile('packages/one-v3/src/build/one-icon.png') })
  const alternates = alternateIcons(app)
  if (alternates.length && !app.icon)
    throw new Error('native.app.alternateIcons requires a primary icon')
  const iconNames = new Set(['primary', 'appicon'])
  for (const { name } of alternates) {
    const normalized = name.toLowerCase()
    if (!/^[A-Za-z][A-Za-z0-9_]*$/.test(name) || iconNames.has(normalized))
      throw new Error(`Invalid Android alternate icon name: ${name}`)
    iconNames.add(normalized)
  }
  if (adaptive) {
    const foreground = image('drawable', 'one_icon_foreground', adaptive.foreground)
    const background = adaptive.background
      ? image('drawable', 'one_icon_background', adaptive.background)
      : '@color/one_icon_background'
    if (!adaptive.background)
      write(
        join(resources, 'values/icon.xml'),
        `<resources><color name="one_icon_background">${xml(adaptive.backgroundColor ?? '#ffffff')}</color></resources>`,
      )
    const layers = `<background android:drawable="${background}" /><foreground android:drawable="${foreground}" />`
    const adaptiveResource = (qualifier: number, extra: string) =>
      write(
        join(resources, `mipmap-anydpi-v${qualifier}/one_icon.xml`),
        `<adaptive-icon xmlns:android="${androidNamespace}">${layers}${extra}</adaptive-icon>`,
      )
    adaptiveResource(26, '')
    if (adaptive.monochrome) {
      const monochrome = image('drawable', 'one_icon_monochrome', adaptive.monochrome)
      adaptiveResource(33, `<monochrome android:drawable="${monochrome}" />`)
    }
    icon = '@mipmap/one_icon'
  }
  const launcher = 'dev.peach.core.OneIconLauncherActivity'
  let launcherSource: string | undefined
  let launchers = ''
  if (app.icon && alternates.length) {
    if (adaptive) image('drawable', 'one_icon_preview', app.icon.source)
    const alias = (name: string, resource: string, enabled: boolean) =>
      `<activity-alias android:name=".${name}" android:targetActivity="${launcher}" android:enabled="${enabled}" android:exported="true" android:icon="${resource}" android:label="@string/one_app_name">
      ${launcherFilter}
    </activity-alias>`
    launchers = [
      `<activity android:name="${launcher}" android:exported="false" android:taskAffinity="" android:excludeFromRecents="true" android:theme="@android:style/Theme.NoDisplay" />`,
      alias('Primary', '@mipmap/one_icon', true),
      ...alternates.map(({ name, resource, source }) =>
        alias(name, image('mipmap', resource, source), false),
      ),
    ].join('\n    ')
    launcherSource = join(output, 'OneIconLauncherActivity.java')
    write(
      launcherSource,
      `package dev.peach.core;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

public final class OneIconLauncherActivity extends Activity {
  @Override protected void onCreate(Bundle state) {
    super.onCreate(state);
    startActivity(new Intent(getIntent()).setClassName(getPackageName(), "${activity}")
        .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP
            | Intent.FLAG_ACTIVITY_SINGLE_TOP));
    finish();
  }
}`,
    )
  }

  const style = (
    qualifier: string,
    dark: boolean,
    splash?: { backgroundColor: string; source?: string },
  ) => {
    const theme = dark ? 'Theme.Material.NoActionBar' : 'Theme.Material.Light.NoActionBar'
    const artwork =
      splash?.source &&
      image('drawable', dark ? 'one_splash_dark' : 'one_splash', splash.source)
    const splashItems = splash
      ? `<item name="android:windowSplashScreenBackground">${xml(splash.backgroundColor)}</item>${artwork ? `<item name="android:windowSplashScreenAnimatedIcon">${artwork}</item>` : ''}`
      : ''
    write(
      join(resources, `values${qualifier}/theme.xml`),
      `<resources><style name="OneAppTheme" parent="android:style/${theme}">${splashItems}</style></resources>`,
    )
  }
  const dark = app.userInterfaceStyle === 'dark'
  style('', dark)
  if (app.splash)
    style('-v31', dark, dark ? { ...app.splash, ...app.splash.dark } : app.splash)
  if ((app.userInterfaceStyle ?? 'automatic') === 'automatic') {
    style('-night', true)
    if (app.splash) style('-night-v31', true, { ...app.splash, ...app.splash.dark })
  }

  const schemes = [app.scheme ?? []]
    .flat()
    .map((scheme) => intentFilter(`android:scheme="${xml(scheme)}"`))
  const appLinks = (android.appLinks ?? []).map(({ host, pathPrefix }) =>
    intentFilter(
      `android:scheme="https" android:host="${xml(host)}"${pathPrefix ? ` android:pathPrefix="${xml(pathPrefix)}"` : ''}`,
      true,
    ),
  )
  const orientation =
    app.orientation && app.orientation !== 'default' ? app.orientation : 'unspecified'
  const audioService =
    activity === 'dev.peach.core.PeachActivity'
      ? 'dev.peach.core.PeachAudioService'
      : 'com.margelo.nitro.one.OneAudioService'
  const backgroundAudio = app.audio?.background
    ? `<meta-data android:name="one.audio.background" android:value="true" />\n    <service android:name="${audioService}" android:exported="false" android:foregroundServiceType="mediaPlayback" />`
    : ''
  const billing = android.playBillingPublicKey
    ? `<meta-data android:name="one.playBilling.publicKey" android:value="${xml(android.playBillingPublicKey)}" />`
    : ''
  const notifications =
    app.notifications && activity === 'dev.peach.core.PeachActivity'
      ? `<receiver android:name="dev.peach.core.PeachNotifications" android:exported="false">
      <intent-filter><action android:name="android.intent.action.BOOT_COMPLETED" /></intent-filter>
    </receiver>`
      : ''
  const push = firebase
    ? `<service android:name="dev.peach.core.PeachPushService" android:exported="false">
      <intent-filter><action android:name="com.google.firebase.MESSAGING_EVENT" /></intent-filter>
    </service>`
    : ''
  const fileProvider =
    activity === 'dev.peach.core.PeachActivity'
      ? `<provider android:name="androidx.core.content.FileProvider" android:authorities="${android.applicationId}.one.capture" android:exported="false" android:grantUriPermissions="true">
      <meta-data android:name="android.support.FILE_PROVIDER_PATHS" android:resource="@xml/one_capture" />
    </provider>`
      : ''
  if (fileProvider)
    write(
      join(resources, 'xml/one_capture.xml'),
      `<paths>${app.imagePicker?.camera === undefined ? '' : '<cache-path name="capture" path="one-capture/" />'}<cache-path name="clipboard" path="one-clipboard/" /></paths>`,
    )
  const manifest = join(output, 'AndroidManifest.xml')
  const hostQueries = `<queries>
    <intent><action android:name="android.speech.RecognitionService" /></intent>
    <intent><action android:name="android.intent.action.TTS_SERVICE" /></intent>
    <intent><action android:name="android.support.customtabs.action.CustomTabsService" /></intent>
  </queries>`
  write(
    manifest,
    `<manifest xmlns:android="${androidNamespace}" xmlns:tools="http://schemas.android.com/tools" package="${android.applicationId}" android:versionCode="${versionCode}" android:versionName="${xml(app.version ?? '1.0.0')}">
  ${androidPermissions(app).join('\n  ')}
  ${hostQueries}
  <application android:label="@string/one_app_name" android:theme="@style/OneAppTheme" android:supportsRtl="true" android:extractNativeLibs="${extractNativeLibs}"${icon ? ` android:icon="${icon}"` : ''}>
    <profileable android:shell="true" />
    <activity android:name="${activity}" android:exported="true" android:launchMode="singleTask" android:screenOrientation="${orientation}" android:configChanges="keyboard|keyboardHidden|orientation|screenLayout|screenSize|smallestScreenSize|uiMode" android:enableOnBackInvokedCallback="true">
      ${launcherSource ? '' : launcherFilter}
      ${[...schemes, ...appLinks].join('\n')}
    </activity>
    ${launchers}
    ${backgroundAudio}
    ${billing}
    ${notifications}
    ${push}
    ${fileProvider}
  </application>
</manifest>`,
  )
  return { manifest, resources, assets, minSdk, targetSdk, compileSdk, launcherSource }
}
