---
title: App Info
description: The app's configured identity and installed-binary version, read synchronously
---

`One.AppInfo` is the app's identity. `name`, `scheme`, `url` and `meta` come
from the `app` block of `one.config.ts` and read the same on web, in server
and SSR code, and on every native platform. `version`, `build` and
`applicationId` describe the installed binary: use them for a version row in
settings, to tag error reports, or to compare the running binary against a
minimum build. For the device and OS, see [`One.Device`](device.md).

On iOS the binary fields come from the bundle (`CFBundleShortVersionString`,
`CFBundleVersion`, `CFBundleIdentifier`). On Android they come from the
package (`versionName`, `versionCode`, `applicationId`). On web there is
no installed binary: `version` is `app.version`, and `build` and
`applicationId` are always null.

```ts one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: {
    name: 'My App',
    scheme: 'myapp',
    url: 'https://app.example.com',
    version: '1.0.0',
    meta: { tagline: 'Plans that keep up with you.' },
  },
} satisfies OneProjectOptions
```

## Usage

```tsx components/Header.tsx
import { One } from 'one'

export function Header() {
  return (
    <header>
      <h1>{One.AppInfo.name}</h1>
      <p>{One.AppInfo.meta.tagline}</p>
    </header>
  )
}
```

`meta` is typed from the config: the generated `routes.d.ts` (written beside
your routes by `one dev`, `one build` and `one check`) extends `AppMeta` with
the type of `app.meta`, so reading a key that is not there is a type error.

```tsx
import { One } from 'one'

function VersionRow() {
  return (
    <span>
      {One.AppInfo.version} ({One.AppInfo.build})
    </span>
  )
}
```

Every field reads synchronously. The binary fields are read from native code
on first access and then frozen; the binary cannot change under a running
process, so they never go stale.

## How it works

The configured fields are compiled into every bundle from the `app` block,
so they never need a native read. The binary fields are read from native
code the first time one is accessed, then frozen. On native they always
describe the installed binary, never bundle-time values: after an
over-the-air update the bundle and the binary disagree, which is exactly
when a build comparison must read the binary. A binary that cannot report a
field yields null rather than a guess. The build is a string on both
platforms, so display and comparison code needs no platform branch.

Prebuild stamps the binary values from config: `app.version` becomes the
marketing version and `versionName`, `app.name` the display name,
`ios.buildNumber` the current project version, and `android.versionCode`
the version code. Missing fields keep the template defaults, so a store
build must set `app.version`, `ios.buildNumber` and `android.versionCode`.

## API reference

<PropsTable
  title="Fields"
  source="app-info/types.ts#AppInfo"
  data={[
    {
      "name": "name",
      "type": "string | null",
      "description": "Display name from app.name. Null without an app block."
    },
    {
      "name": "scheme",
      "type": "string | null",
      "description": "Deep link scheme from app.scheme."
    },
    {
      "name": "url",
      "type": "string | null",
      "description": "The app's URL from app.url."
    },
    {
      "name": "meta",
      "type": "Readonly<AppMeta>",
      "description": "app.meta, typed from the project's config. Empty without one."
    },
    {
      "name": "version",
      "type": "string | null",
      "description": "Marketing version. Null when unknown."
    },
    {
      "name": "build",
      "type": "string | null",
      "description": "Binary build, stringified. Null when unknown."
    },
    {
      "name": "applicationId",
      "type": "string | null",
      "description": "Bundle id on iOS, application id on Android."
    },
    {
      "name": "bundleURL",
      "type": "string | null",
      "description": "URL of the running JavaScript bundle, including a development server URL. Null on web."
    }
  ]}
/>

`One.AppInfo.reload()` reopens the app on the same installed version; on
web it reloads the page. The default Android host does not provide it yet.

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Name, scheme, URL, meta | Config | Config | Config |
| Version | Bundle short version | Package version name | Build-time value |
| Build | Bundle version | Version code, as text | Always null |
| Install id | Bundle id | Application id | Always null |

## Limits and gotchas

- **Null means unknown, never guessed.** Hide the row rather than show a
  placeholder.
- **The binary is not the bundle.** After an over-the-air update `version`,
  `build` and `applicationId` still describe the installed binary, while
  `name`, `scheme`, `url` and `meta` come with the new bundle. Gate features
  that need native code on the binary fields.
- **Set all three version fields for store builds.** Template defaults ship
  when config omits them, and a default version on a store binary confuses
  triage.
- **Web has no build or application id.** Only the configured marketing
  version exists there.
- **Meta holds JSON values.** It is compiled into every client bundle, so
  keep secrets out of it.

## Examples

### Show a settings version row

```tsx
import { One } from 'one'

function SettingsVersion() {
  const { version, build, applicationId } = One.AppInfo
  if (!version) return null
  return (
    <span>
      {version} ({build}) {applicationId}
    </span>
  )
}
```

A null version hides the row instead of showing a guess.

### Gate a feature on a minimum build

```tsx
import { One } from 'one'

function needsUpdate(minBuild: number) {
  const build = Number(One.AppInfo.build)
  if (!Number.isFinite(build)) return false
  return build < minBuild
}
```

Builds compare numerically, which assumes a numeric `ios.buildNumber`
(Android's version code always is). An unknown build never asks for an
update, so missing data never blocks a user.
