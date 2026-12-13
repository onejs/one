---
title: "Images"
description: "Import images with build-time dimensions and blur placeholders using ?imagedata and getImageData."
---

An `?imagedata` import gives an image's dimensions and a small blur placeholder (`blurDataURL`), computed at build time.

## Setup

Add `sharp` to the app, which One uses to read images:

```bash
bun add sharp
```

Without `sharp`, imports still resolve, with zero dimensions and an empty `blurDataURL`, and One prints a warning.

## Usage

Add `?imagedata` to an image import, from `public/` (a path starting with `/`) or a relative path:

```tsx fileName=components/HeroBanner.tsx
import hero from '/images/hero.webp?imagedata'

export function HeroBanner() {
  return (
    <img
      src={hero.src}
      width={hero.width}
      height={hero.height}
      alt="Hero"
      style={{ display: 'block', maxWidth: '100%', height: 'auto' }}
    />
  )
}
```

`ImageData` is exported from `one`:

```ts
import type { ImageData } from 'one'

// { src: string; width: number; height: number; blurDataURL: string }
```

## Progressive blur placeholder

```tsx fileName=components/BlurImage.tsx
import hero from '/images/hero.webp?imagedata'
import { useState } from 'react'

export function BlurImage() {
  const [loaded, setLoaded] = useState(false)

  return (
    <div style={{ position: 'relative', overflow: 'hidden' }}>
      <img
        src={hero.blurDataURL}
        width={hero.width}
        height={hero.height}
        alt=""
        style={{
          position: 'absolute',
          inset: 0,
          width: '100%',
          height: '100%',
          filter: 'blur(20px)',
          opacity: loaded ? 0 : 1,
          transition: 'opacity 0.25s ease',
        }}
      />
      <img
        src={hero.src}
        width={hero.width}
        height={hero.height}
        alt="Hero"
        onLoad={() => setLoaded(true)}
        style={{ display: 'block', width: '100%', height: 'auto' }}
      />
    </div>
  )
}
```

## Programmatic usage

In a loader or build script, call `getImageData` from `one/image`:

```ts
import { getImageData } from 'one/image'

const meta = await getImageData('/images/hero.webp')
```

Any format `sharp` reads works, including JPEG, PNG, WebP, AVIF, GIF, TIFF and SVG. For image caching and transitions on native, see [`UI.Image`](native/image.md).

## `public/` on native

A root path such as `<img src="/images/hero.webp">`, or the `src` of an `?imagedata` import from `public/`, loads from `public/` on every platform. `one dev` serves it from the dev server. iOS, Android and macOS release builds copy `public/` into the app, so these images load offline.

Keep large web-only files (videos, social cards) out of the app with [`native.public`](configuration.md#native):

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: { name: 'Tidekeep' },
  native: { public: ['images/**', 'poster.png'] },
} satisfies OneProjectOptions
```

`one check` and native `one build` warn when the copied files pass 25 MB or 500 files, or when one is over 1 MB.
