---
title: "Deep linking"
description: "Route custom URL schemes and universal links to web, iOS, and Android screens with router.linking and the app block."
---

Deep links open a route from an outside URL, such as `myapp://settings/profile` or `https://example.com/app/settings/profile`.

## Configuration

Set the app's scheme and `router.linking` in `one.config.ts`. `app.scheme` is added to `router.linking.scheme`:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: {
    name: 'MyApp',
    scheme: 'myapp',
  },
  native: {
    app: {
      ios: {
        bundleId: 'com.example.myapp',
        associatedDomains: ['applinks:example.com'],
      },
      android: {
        applicationId: 'com.example.myapp',
      },
    },
  },
  router: {
    linking: {
      prefixes: ['https://example.com/app'],
    },
  },
} satisfies OneProjectOptions
```

Opening `myapp://settings/profile` or `https://example.com/app/settings/profile` removes the matching prefix and opens `routes/settings/profile.tsx`.

## Prefix matching rules

- A `scheme` such as `'myapp'` matches `myapp://` and `myapp:///`.
- A prefix matches only at a path boundary: the whole URL, or the prefix followed by `/`, `?` or `#`. When several match, the longest wins.

## Links your app handles itself

Some links bring people back from another app, such as the end of a sign-in, and shouldn't open a screen. List their paths in `router.linking.exclude`:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  router: {
    linking: {
      exclude: ['/signed-in'],
    },
  },
} satisfies OneProjectOptions
```

`myapp://signed-in?result=ok` now leaves the current screen open. Your code still receives the link from `One.Linking.subscribe(fn)`, or from `One.Linking.initialURL()` when the link launched the app, which then opens its usual first screen. Each entry starts with `/` and matches that whole path, whatever its query or fragment.

## Platform setup and testing

- **Web**: URLs are already routes, so the web ignores `router.linking`.
- **iOS**: `app.scheme` registers the URL scheme (`CFBundleURLTypes`), and `native.app.ios.associatedDomains` registers universal links (`applinks:example.com`, which the site backs with `.well-known/apple-app-site-association`). Test on a simulator with:

```bash
xcrun simctl openurl booted myapp://settings/profile
```

- **Android**: `app.scheme` registers an intent filter. Host `.well-known/assetlinks.json` for verified App Links, and test with:

```bash
adb shell am start -W -a android.intent.action.VIEW -d "myapp://settings/profile"
```

To read or open URLs from app code, use `One.Linking.initialURL()`, `One.Linking.subscribe(fn)` and `One.Linking.open(url)`. [`useSitemap()`](hooks-useSitemap.md) lists every route.
