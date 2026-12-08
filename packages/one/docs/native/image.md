---
title: Image
description: Local and remote images with React Native's source shapes and load events
---

<NativeHero
  src="/native/image.webp"
  alt="UI.Image on iOS and Android: a photo grid loaded from remote URLs"
/>

`UI.Image` shows a remote URL or a bundled image. It renders an `img`
element: on iOS and Android One's native renderer loads and draws it, and
on web the browser does. It takes React Native's `Image` source shapes and
load events, so code written against that API carries over.

## Usage

```tsx
import * as UI from 'one/ui'

function Avatar({ url }: { url: string }) {
  return <UI.Image source={{ uri: url }} style={{ width: 48, height: 48 }} />
}
```

Give the image a size; it does not size itself to the picture.

## How it works

`source` is a URL string or `{ uri }`. An imported or `require()`d image
is a URL string in a One app (see [Fonts and assets](fonts.md)), so
bundled images work on every platform. A numeric asset id from a React
Native package throws.

The events follow React Native: `onLoadStart` fires when a source starts
loading, then `onLoad` with the pixel size or `onError` with a message,
then `onLoadEnd`. `resizeMode` maps to `object-fit`: `cover`, `contain`,
`center` (natural size, centered) and `stretch`.

## API reference

<PropsTable
  title="UI.Image"
  source="ui/imageTypes.ts#ImageProps"
  data={[
    {
      "name": "source",
      "required": true,
      "type": "string | number | { uri: string }",
      "description": "A URL or a { uri } object. Imported and required images are URL strings."
    },
    {
      "name": "resizeMode",
      "type": "\"cover\" | \"contain\" | \"center\" | \"stretch\"",
      "default": "\"cover\"",
      "description": "How the picture fits when its shape differs from the view."
    },
    {
      "name": "recyclingKey",
      "type": "string",
      "description": "React Native compatibility builds only: when it changes, the image remounts. Ignored by default builds."
    },
    {
      "name": "onLoad",
      "type": "(event: { nativeEvent: { source: { uri: string; width: number; height: number } } }) => void",
      "description": "The image loaded, with its size in pixels."
    },
    {
      "name": "onError",
      "type": "(event: { nativeEvent: { error: string } }) => void",
      "description": "The image failed to load."
    }
  ]}
/>

The image also takes `style`, `alt`, `onLoadStart`, `onLoadEnd`, and view
props such as `aria-label` and `data-testid`.

## Limits and gotchas

- **The view is empty while loading.** There is no placeholder prop. Put a
  background color on the image or a view behind it if the gap should show.
- **Round corners with a parent.** Wrap the image in an element with
  `borderRadius` and `overflow: 'hidden'`, which also gives a placeholder
  its shape.

## Examples

### Show a placeholder until the photo loads

```tsx examples/native/Photo.tsx
import { useState } from 'react'
import * as UI from 'one/ui'

export function Photo({ url }: { url: string }) {
  const [loaded, setLoaded] = useState(false)
  return (
    <div style={{ width: 240, height: 160, borderRadius: 12, overflow: 'hidden', backgroundColor: '#e5e5e5' }}>
      <UI.Image
        source={url}
        style={{ flex: 1, opacity: loaded ? 1 : 0 }}
        onLoad={() => setLoaded(true)}
      />
    </div>
  )
}
```

The gray parent shows until `onLoad`, and it also rounds the corners on every
platform.

### Size to the picture's shape

```tsx examples/native/Banner.tsx
import { useState } from 'react'
import * as UI from 'one/ui'

export function Banner({ url }: { url: string }) {
  const [ratio, setRatio] = useState(2)
  return (
    <UI.Image
      source={url}
      style={{ width: '100%', aspectRatio: ratio }}
      onLoad={({ nativeEvent }) => setRatio(nativeEvent.source.width / nativeEvent.source.height)}
    />
  )
}
```

`onLoad` reports the pixel size, so the banner keeps a guessed ratio until the
picture arrives and then takes its real shape.
