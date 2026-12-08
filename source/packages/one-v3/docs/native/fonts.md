---
title: Fonts and assets
description: Reference local files from JavaScript and CSS on web and native.
---

Import an asset to get its URL. The same code works on web and in native
builds.

```tsx
import logo from './assets/logo.png'

export function Logo() {
  return <img src={logo} alt="Logo" />
}
```

`require('./assets/logo.png')` also returns a URL string in a One app.
`new URL('./assets/logo.png', import.meta.url)` returns a `URL` object.
Use its `.href` when you need a string.

One serves asset imports from the dev server during development. Web builds
emit hashed URLs for assets referenced in JavaScript and CSS. iOS, Android,
and macOS release builds package the files and resolve their URLs on the
device. Keep each path literal so the compiler can find the file.

React Native compatibility builds use React Native asset IDs for images in
installed packages.

## Use an asset from CSS

Paths in `url()` are relative to the stylesheet. A path that starts with
`/` can refer to a file in the project's `public` directory.

```css
@font-face {
  font-family: Article;
  src: url('./assets/InstrumentSerif-Regular.ttf') format('truetype');
}

.article {
  font-family: Article, serif;
  background-image: url('./assets/paper.png');
}
```

Import the stylesheet from your app. Web and native device builds register the
font under the `font-family` name from the rule.

## Load a font at runtime

Use `UI.Fonts.load` for fonts chosen at runtime. Pass an imported font URL
or a URL supplied by your app.

```tsx
import * as UI from 'one/ui'
import italic from './assets/InstrumentSerif-Italic.ttf'

async function loadItalic() {
  await UI.Fonts.load({ 'InstrumentSerif-Italic': italic })
}
```

Use the font's PostScript name as the key and in `fontFamily`; it is often
the file name without the extension. On Android a wrong key still
registers the font and `isLoaded` reports it, so check the name. A font
loaded at runtime stays available until the process exits. The iOS loader
caches fonts downloaded over HTTP and HTTPS, including fonts from the
development server.

<PropsTable
  title="UI.Fonts"
  source="fonts/types.ts#Fonts"
  data={[
    {
      "name": "load",
      "type": "(fonts: FontMap) => Promise<void>",
      "description": "Load every font in the map. Resolves when all are usable; rejects with the first failure."
    },
    {
      "name": "isLoaded",
      "type": "(name: string) => boolean",
      "description": "Whether a font is ready to use, synchronously. Native platforms also report bundled and system fonts."
    }
  ]}
/>

`useFonts(fonts)`, imported from `one`, loads the map once on mount and
returns `[loaded, error]`. When every font is already usable, `loaded`
starts as `true`. Later changes to the map are ignored.
