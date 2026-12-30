import { copyFileSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { basename, dirname, extname, join, resolve } from 'node:path'
import { frameworkFile } from '@one/bundler/framework-files'
import { androidVersionName } from './androidVersionName'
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

// the home screen widget the plain host draws from one/widgets writes; the
// ios widgets block names it and its families size it (2x2, 4x2, 4x4 cells)
function writeWidgetResources(
  resources: string,
  widgets: NonNullable<NonNullable<NativeAppManifest['ios']>['widgets']>,
) {
  const cells = new Map<string, readonly [number, number]>([
    ['systemSmall', [2, 2]],
    ['systemMedium', [4, 2]],
    ['systemLarge', [4, 4]],
  ])
  const sizes = (widgets.families ?? ['systemSmall', 'systemMedium']).flatMap(
    (family) => {
      const size = cells.get(family)
      return size ? [size] : []
    },
  )
  if (!sizes.length) return ''
  const [width, height] = sizes[0]
  const maxWidth = Math.max(...sizes.map(([cellWidth]) => cellWidth))
  const maxHeight = Math.max(...sizes.map(([, cellHeight]) => cellHeight))
  const dp = (count: number) => `${count * 73 - 16}dp`
  const resize = [
    ...(maxWidth > width ? ['horizontal'] : []),
    ...(maxHeight > height ? ['vertical'] : []),
  ]
  write(
    join(resources, 'xml/one_widget.xml'),
    `<appwidget-provider xmlns:android="${androidNamespace}" android:minWidth="${dp(width)}" android:minHeight="${dp(height)}" android:targetCellWidth="${width}" android:targetCellHeight="${height}" android:maxResizeWidth="${dp(maxWidth)}" android:maxResizeHeight="${dp(maxHeight)}" android:resizeMode="${resize.join('|') || 'none'}" android:updatePeriodMillis="0" android:initialLayout="@layout/one_widget_root" android:previewLayout="@layout/one_widget_root" android:description="@string/one_widget_description" android:widgetCategory="home_screen" />`,
  )
  write(
    join(resources, 'values/one_widget.xml'),
    `<resources><string name="one_widget_label">${xml(widgets.displayName)}</string><string name="one_widget_description">${xml(widgets.description)}</string></resources>`,
  )
  const ns = `xmlns:android="${androidNamespace}"`
  const node = 'android:id="@+id/one_widget_node"'
  const wrap = 'android:layout_width="wrap_content" android:layout_height="wrap_content"'
  const fill = 'android:layout_width="match_parent" android:layout_height="match_parent"'
  const primary = 'android:textColor="?android:attr/textColorPrimary"'
  const layouts: Record<string, string> = {
    // .containerBackground(.fill.tertiary) inside the system's 16pt content margins
    one_widget_root: `<FrameLayout ${ns} android:id="@android:id/background" ${fill} android:background="?android:attr/colorBackground" android:padding="16dp"><LinearLayout android:id="@+id/one_widget_container" ${fill} android:gravity="start|center_vertical" /></FrameLayout>`,
    one_widget_default: `<LinearLayout ${ns} ${wrap} android:orientation="vertical"><TextView android:id="@+id/one_widget_title" ${wrap} ${primary} android:textSize="17sp" android:fontFamily="sans-serif-medium" android:maxLines="1" android:ellipsize="end" /><TextView android:id="@+id/one_widget_value" ${wrap} ${primary} android:layout_marginTop="8dp" android:textSize="22sp" android:textStyle="bold" android:maxLines="1" android:ellipsize="end" /><TextView android:id="@+id/one_widget_subtitle" ${wrap} ${primary} android:layout_marginTop="8dp" android:textSize="12sp" android:maxLines="1" android:ellipsize="end" /></LinearLayout>`,
    one_widget_vstack: `<LinearLayout ${ns} ${node} ${wrap} android:orientation="vertical" />`,
    one_widget_hstack: `<LinearLayout ${ns} ${node} ${wrap} android:orientation="horizontal" />`,
    one_widget_zstack: `<FrameLayout ${ns} ${node} ${wrap} />`,
    one_widget_cell: `<LinearLayout ${ns} ${node} ${fill} />`,
    one_widget_text: `<TextView ${ns} ${node} ${wrap} ${primary} android:ellipsize="end" />`,
    one_widget_gap: `<FrameLayout ${ns} ${node} android:layout_width="0dp" android:layout_height="0dp" />`,
    one_widget_spacer: `<FrameLayout ${ns} ${node} android:layout_width="0dp" android:layout_height="0dp" android:layout_weight="1" />`,
    one_widget_divider: `<FrameLayout ${ns} ${node} android:layout_width="match_parent" android:layout_height="1px" android:background="?android:attr/listDivider" />`,
    one_widget_divider_vertical: `<FrameLayout ${ns} ${node} android:layout_width="1px" android:layout_height="match_parent" android:background="?android:attr/listDivider" />`,
    one_widget_progress: `<ProgressBar ${ns} ${node} style="@android:style/Widget.Material.ProgressBar.Horizontal" android:layout_width="match_parent" android:layout_height="wrap_content" android:indeterminate="false" />`,
    one_widget_gauge: `<ProgressBar ${ns} ${node} style="@android:style/Widget.Material.ProgressBar.Horizontal" android:layout_width="48dp" android:layout_height="48dp" android:indeterminate="false" android:progressDrawable="@drawable/one_widget_ring" />`,
    one_widget_rectangle: `<FrameLayout ${ns} ${node} ${fill} android:background="@android:color/white" android:backgroundTint="?android:attr/textColorPrimary" />`,
    one_widget_circle: `<FrameLayout ${ns} ${node} ${fill} android:background="@drawable/one_widget_oval" android:backgroundTint="?android:attr/textColorPrimary" />`,
  }
  for (const [name, layout] of Object.entries(layouts))
    write(join(resources, `layout/${name}.xml`), layout)
  write(
    join(resources, 'drawable/one_widget_oval.xml'),
    `<shape ${ns} android:shape="oval"><solid android:color="@android:color/white" /></shape>`,
  )
  write(
    join(resources, 'drawable/one_widget_ring.xml'),
    `<layer-list ${ns}><item android:id="@android:id/background"><shape android:shape="ring" android:innerRadiusRatio="2.6" android:thicknessRatio="12" android:useLevel="false"><solid android:color="?android:attr/colorControlHighlight" /></shape></item><item android:id="@android:id/progress"><rotate android:fromDegrees="270" android:toDegrees="270"><shape android:shape="ring" android:innerRadiusRatio="2.6" android:thicknessRatio="12" android:useLevel="true"><solid android:color="?android:attr/colorAccent" /></shape></rotate></item></layer-list>`,
  )
  return `<receiver android:name="dev.peach.core.PeachWidgets" android:exported="true" android:label="@string/one_widget_label">
      <intent-filter><action android:name="android.appwidget.action.APPWIDGET_UPDATE" /></intent-filter>
      <meta-data android:name="android.appwidget.provider" android:resource="@xml/one_widget" />
    </receiver>`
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
  add('ACCESS_NETWORK_STATE')
  add('USE_BIOMETRIC')
  add('DETECT_SCREEN_CAPTURE')
  add('DETECT_SCREEN_RECORDING')
  if (app.imagePicker?.camera !== undefined) add('CAMERA')
  if (app.speech || app.audio?.microphone !== undefined) add('RECORD_AUDIO')
  if (app.photoLibrary?.readWrite !== undefined) {
    add('READ_EXTERNAL_STORAGE', 32)
    add('READ_MEDIA_IMAGES')
    add('READ_MEDIA_VIDEO')
    add('READ_MEDIA_VISUAL_USER_SELECTED')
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
    // android asks for the always grant separately, for region monitoring and background watches
    if (app.location.alwaysAndWhenInUse !== undefined || app.location.background)
      add('ACCESS_BACKGROUND_LOCATION')
    if (app.location.background) {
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
  // background task jobs persist across a reboot
  if (app.ios?.backgroundTasks) add('RECEIVE_BOOT_COMPLETED')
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
  reactActivity: boolean,
  // signed with the debug key, which no store accepts
  testable: boolean,
  devHost?: string,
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
  // the plain host's activity, including the Nitro subclass of it
  const plain = !reactActivity
  const firebase = plain && androidPushConfig(app)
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
      : {
          foreground: frameworkFile('packages/one-v3/src/build/one-icon.png'),
        })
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
        .putExtra("dev.peach.core.LAUNCHER_HANDOFF", true)
        .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP
            | Intent.FLAG_ACTIVITY_SINGLE_TOP));
    finish();
  }
}`,
    )
  }

  // android stretches the splash artwork over a 288 dp square and shows a 192 dp circle of it.
  // it draws that square smaller first, so only insets relative to it come out at their size
  const splashArtwork = (dark: boolean, source: string, width?: number) => {
    const name = dark ? 'one_splash_dark' : 'one_splash'
    const artwork = image('drawable', name, source)
    if (width === undefined || extname(source).toLowerCase() !== '.png') return artwork
    const png = readFileSync(resolve(root, source))
    const height = (width * png.readUInt32BE(20)) / png.readUInt32BE(16)
    const inset = (size: number) => `${Math.max(0, (1 - size / 288) * 50)}%`
    write(
      join(resources, 'drawable', `${name}_sized.xml`),
      `<inset xmlns:android="${androidNamespace}" android:drawable="${artwork}" android:insetLeft="${inset(width)}" android:insetRight="${inset(width)}" android:insetTop="${inset(height)}" android:insetBottom="${inset(height)}" />`,
    )
    return `@drawable/${name}_sized`
  }

  const style = (
    qualifier: string,
    dark: boolean,
    splash?: { backgroundColor: string; source?: string; width?: number },
  ) => {
    const base = plain ? 'android:style/Theme.Material' : 'Theme.AppCompat'
    const theme = base + (dark ? '.NoActionBar' : '.Light.NoActionBar')
    const artwork = splash?.source && splashArtwork(dark, splash.source, splash.width)
    const splashItems = splash
      ? `<item name="android:windowSplashScreenBackground">${xml(splash.backgroundColor)}</item>${artwork ? `<item name="android:windowSplashScreenAnimatedIcon">${artwork}</item>` : ''}`
      : ''
    write(
      join(resources, `values${qualifier}/theme.xml`),
      `<resources><style name="OneAppTheme" parent="${theme}">${splashItems}</style></resources>`,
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

  // one accepts list drives the iOS share extension and these share intents
  const accepts = plain ? app.ios?.shareExtension?.accepts : undefined
  const shareTypes = accepts
    ? [
        ...(accepts.text || accepts.webURLs ? [['text/plain', 1] as const] : []),
        ...(accepts.images ? [['image/*', accepts.images] as const] : []),
        ...(accepts.videos ? [['video/*', accepts.videos] as const] : []),
        ...(accepts.files ? [['*/*', accepts.files] as const] : []),
      ]
    : []
  const shareFilters = shareTypes.flatMap(([type, count]) =>
    (count > 1 ? ['SEND', 'SEND_MULTIPLE'] : ['SEND']).map(
      (action) => `<intent-filter>
        <action android:name="android.intent.action.${action}" />
        <category android:name="android.intent.category.DEFAULT" />
        <data android:mimeType="${type}" />
      </intent-filter>`,
    ),
  )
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
  const foregroundTypes = [
    ...(app.audio?.background ? ['mediaPlayback'] : []),
    ...(plain && app.location?.background ? ['location'] : []),
  ]
  const foregroundService = foregroundTypes.length
    ? `${app.audio?.background ? '<meta-data android:name="one.audio.background" android:value="true" />\n    ' : ''}<service android:name="${plain ? 'dev.peach.core.PeachForegroundService' : 'com.margelo.nitro.one.OneAudioService'}" android:exported="false" android:foregroundServiceType="${foregroundTypes.join('|')}" />`
    : ''
  // one identifier list drives BGTaskScheduler and these JobScheduler jobs
  const tasks = plain ? app.ios?.backgroundTasks : undefined
  const backgroundTasks = tasks
    ? `${(['refresh', 'processing'] as const)
        .map((kind) =>
          tasks[kind]?.length
            ? `<meta-data android:name="one.backgroundTasks.${kind}" android:value="${xml(tasks[kind].join(','))}" />\n    `
            : '',
        )
        .join(
          '',
        )}<service android:name="dev.peach.core.PeachBackgroundTasks" android:permission="android.permission.BIND_JOB_SERVICE" android:exported="false" />`
    : ''
  // saving to the media library needs no runtime permission, only this declaration
  const photoAdd =
    plain &&
    (app.photoLibrary?.addOnly !== undefined || app.photoLibrary?.readWrite !== undefined)
      ? '<meta-data android:name="one.photoLibrary.add" android:value="true" />'
      : ''
  const widgets =
    plain && app.ios?.widgets ? writeWidgetResources(resources, app.ios.widgets) : ''
  const mapsKey = android.googleMapsApiKey
    ? `<meta-data android:name="com.google.android.geo.API_KEY" android:value="${xml(android.googleMapsApiKey)}" />`
    : ''
  const cloudProjectNumber = plain ? android.cloudProjectNumber : undefined
  if (cloudProjectNumber !== undefined && !/^\d+$/.test(cloudProjectNumber))
    throw new Error(
      'native.app.android.cloudProjectNumber must be the digits of a Google Cloud project number',
    )
  // a string resource, since a manifest value this long would parse as a float
  if (cloudProjectNumber)
    write(
      join(resources, 'values/one_integrity.xml'),
      `<resources><string name="one_cloud_project_number" translatable="false">${cloudProjectNumber}</string></resources>`,
    )
  const integrity = cloudProjectNumber
    ? '<meta-data android:name="one.integrity.cloudProjectNumber" android:resource="@string/one_cloud_project_number" />'
    : ''
  const billing = android.playBillingPublicKey
    ? `<meta-data android:name="one.playBilling.publicKey" android:value="${xml(android.playBillingPublicKey)}" />`
    : ''
  const notifications =
    app.notifications && plain
      ? `<receiver android:name="dev.peach.core.PeachNotifications" android:exported="false">
      <intent-filter><action android:name="android.intent.action.BOOT_COMPLETED" /></intent-filter>
    </receiver>`
      : ''
  const push = firebase
    ? `<service android:name="dev.peach.core.PeachPushService" android:exported="false">
      <intent-filter><action android:name="com.google.firebase.MESSAGING_EVENT" /></intent-filter>
    </service>`
    : ''
  const fileProvider = plain
    ? `<provider android:name="androidx.core.content.FileProvider" android:authorities="${android.applicationId}.one.capture" android:exported="false" android:grantUriPermissions="true">
      <meta-data android:name="android.support.FILE_PROVIDER_PATHS" android:resource="@xml/one_capture" />
    </provider>`
    : ''
  if (fileProvider)
    write(
      join(resources, 'xml/one_capture.xml'),
      `<paths><cache-path name="cache" path="." /></paths>`,
    )
  // android refuses plain http, which the dev server speaks
  if (devHost)
    write(
      join(resources, 'xml/one_dev_network.xml'),
      `<network-security-config><domain-config cleartextTrafficPermitted="true"><domain includeSubdomains="false">${xml(devHost)}</domain></domain-config></network-security-config>`,
    )
  const manifest = join(output, 'AndroidManifest.xml')
  const hostQueries = `<queries>
    <intent><action android:name="android.speech.RecognitionService" /></intent>
    <intent><action android:name="android.intent.action.TTS_SERVICE" /></intent>
    <intent><action android:name="android.support.customtabs.action.CustomTabsService" /></intent>
  </queries>`
  // minSdk >= 31 ships full system emoji; keep ProcessLifecycleInitializer and ProfileInstallerInitializer for app SDKs
  const startupProvider = `<provider android:name="androidx.startup.InitializationProvider" android:authorities="${android.applicationId}.androidx-startup" android:exported="false" tools:node="merge">
      <meta-data android:name="androidx.emoji2.text.EmojiCompatInitializer" tools:node="remove" />
    </provider>`
  write(
    manifest,
    `<manifest xmlns:android="${androidNamespace}" xmlns:tools="http://schemas.android.com/tools" package="${android.applicationId}" android:versionCode="${versionCode}" android:versionName="${xml(androidVersionName(app))}">
  ${androidPermissions(app).join('\n  ')}
  ${hostQueries}
  <application android:label="@string/one_app_name" android:theme="@style/OneAppTheme" android:supportsRtl="true" android:appComponentFactory="dev.peach.core.PeachApplicationFactory" tools:replace="android:appComponentFactory" android:extractNativeLibs="${reactActivity}"${icon ? ` android:icon="${icon}"` : ''}${devHost ? ' android:networkSecurityConfig="@xml/one_dev_network"' : ''}>
    <profileable android:shell="true" />
    ${testable ? '<meta-data android:name="one.testable" android:value="true" />' : ''}
    <activity android:name="${activity}" android:exported="true" android:launchMode="singleTask" android:screenOrientation="${orientation}" android:configChanges="fontScale|keyboard|keyboardHidden|layoutDirection|locale|orientation|screenLayout|screenSize|smallestScreenSize|uiMode"${plain && app.pictureInPicture ? ' android:supportsPictureInPicture="true"' : ''} android:enableOnBackInvokedCallback="true">
      ${launcherSource ? '' : launcherFilter}
      ${[...schemes, ...appLinks, ...shareFilters].join('\n')}
    </activity>
    ${launchers}
    ${foregroundService}
    ${backgroundTasks}
    ${widgets}
    ${photoAdd}
    ${billing}
    ${mapsKey}
    ${integrity}
    ${notifications}
    ${push}
    ${fileProvider}
    ${startupProvider}
  </application>
</manifest>`,
  )
  return {
    manifest,
    resources,
    assets,
    minSdk,
    targetSdk,
    compileSdk,
    launcherSource,
  }
}
