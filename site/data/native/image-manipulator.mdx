---
title: Image Manipulator
description: Crop, resize, rotate, and encode local images
---

`One.ImageManipulator.transform` reads a local image and writes a new
JPEG, PNG, or WebP file in the app cache. It never changes the source and
needs no photo permission. Use it to prepare uploads, thumbnails and
avatars, or to straighten a photo before replacing its library content.

On iOS it renders through Core Image on its own serial queue, off the
JavaScript thread. On web it draws to a canvas on the main thread and
returns a blob URL. On Android it decodes with `ImageDecoder`, which
applies the file's orientation, and encodes with `Bitmap.compress` on a
worker thread. On macOS it rejects.

## Usage

```tsx
import { One } from 'one'

async function editPhoto(photoUri: string) {
  const edited = await One.ImageManipulator.transform(photoUri, {
    crop: { x: 20, y: 20, width: 400, height: 300 },
    resize: { width: 200 },
    rotate: 90,
    flip: 'horizontal',
    format: 'jpeg',
    quality: 0.8,
  })
  console.log(edited.uri, edited.width, edited.height, edited.size)
}
```

Operations run in a fixed order: crop, resize, rotate, then flip. The
result carries the new file URI, its pixel size, and its encoded byte
length.

## How it works

Crop coordinates are whole pixels from the top left of the upright
source: the EXIF orientation is applied first, mirrored orientations
included. A crop must fit inside the image. Resize takes a width, a
height, or both; one side keeps the aspect ratio, and both set the exact
size. Rotation is clockwise and accepts only 0, 90, 180, or 270 degrees.
Flip mirrors the rotated output horizontally or vertically.

The default format is JPEG at quality 0.9. `quality` runs from 0 to 1 and
applies to JPEG and WebP; passing it with PNG rejects. PNG keeps
transparency and JPEG drops it. WebP is lossy at the given quality; on
iOS it is encoded with Skia's WebP encoder, since ImageIO cannot write
WebP. Output is capped at 25 megapixels and 10,000 pixels per side;
anything larger rejects with `E_IMAGE_INPUT`.

On iOS the source must be a local `file://` URI, so download network
images to a file first. The result is a cache file you own: pass it to
`One.PhotoLibrary.saveImage` to add it to Photos, or delete it with
`One.FileSystem.delete` when finished. On web the source can also be a
data or blob URL, or a remote image that allows cross-origin canvas
access, and the result is a blob URL that `UI.Image`, `<img>` and
`fetch` accept; release it with `URL.revokeObjectURL` when finished.
During server rendering, `transform` rejects.

Failures reject with a coded error: `E_IMAGE_URI` (not a local file URI),
`E_IMAGE_FILE` (no file), `E_IMAGE_DECODE` (not an image),
`E_IMAGE_INPUT` (bad options), `E_IMAGE_ENCODE` (encoding failed), or
`E_IMAGE_FAILED` (anything else, such as a failed write).

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "transform",
      "type": "(uri: string, options: ImageManipulatorOptions) => Promise<ImageTransformResult>",
      "description": "Crop, resize, rotate, flip, and encode. Format defaults to jpeg."
    }
  ]}
/>

<PropsTable
  title="Options"
  source="specs/OneImageManipulator.nitro.ts#ImageTransformOptions"
  data={[
    {
      "name": "crop",
      "type": "ImageCrop",
      "description": "Whole pixels from the top left, applied first."
    },
    {
      "name": "resize",
      "type": "ImageResize",
      "description": "One side keeps ratio; both pin the size."
    },
    {
      "name": "rotate",
      "type": "number",
      "description": "Clockwise degrees: 0, 90, 180, or 270."
    },
    {
      "name": "flip",
      "type": "OneImageFlip",
      "description": "Mirror axis applied after rotation."
    },
    {
      "name": "format",
      "type": "OneImageFormat",
      "description": "jpeg, png, or webp. Default jpeg."
    },
    {
      "name": "quality",
      "type": "number",
      "description": "JPEG or WebP quality from 0 to 1. Default 0.9. Rejects with png."
    }
  ]}
/>

<PropsTable
  title="Crop"
  source="specs/OneImageManipulator.nitro.ts#ImageCrop"
  data={[
    {
      "name": "x",
      "type": "number",
      "description": "Left edge in whole pixels."
    },
    {
      "name": "y",
      "type": "number",
      "description": "Top edge in whole pixels."
    },
    {
      "name": "width",
      "type": "number",
      "description": "Crop width in whole pixels."
    },
    {
      "name": "height",
      "type": "number",
      "description": "Crop height in whole pixels."
    }
  ]}
/>

<PropsTable
  title="Resize"
  source="specs/OneImageManipulator.nitro.ts#ImageResize"
  data={[
    {
      "name": "width",
      "type": "number",
      "description": "Target width. Optional."
    },
    {
      "name": "height",
      "type": "number",
      "description": "Target height. Optional."
    }
  ]}
/>

<PropsTable
  title="Result"
  source="specs/OneImageManipulator.nitro.ts#ImageTransformResult"
  data={[
    {
      "name": "uri",
      "type": "string",
      "description": "The new file, or blob URL on web."
    },
    {
      "name": "width",
      "type": "number",
      "description": "Output width in pixels."
    },
    {
      "name": "height",
      "type": "number",
      "description": "Output height in pixels."
    },
    {
      "name": "size",
      "type": "number",
      "description": "Encoded length in bytes."
    }
  ]}
/>

## Platform differences

| | iOS | Android | macOS | Web |
| --- | --- | --- | --- | --- |
| Engine | Core Image | `ImageDecoder` and `Bitmap` | Rejects | Canvas 2D |
| Accepts | Local files | Local files | | URLs and blobs too |
| Writes | Cache file | Cache file | | Blob URL |

## Limits and gotchas

- **The source is never modified.** Every transform writes a new file.
  Delete results you no longer need so cache stays small.
- **Order is fixed.** Crop always runs before resize, resize before
  rotate, rotate before flip. Compose coordinates in that order.
- **Rotation takes four values.** Only 0, 90, 180, and 270 are accepted;
  anything else rejects with `E_IMAGE_INPUT`.
- **Flip mirrors one axis.** `horizontal` mirrors left to right,
  `vertical` mirrors top to bottom; anything else rejects with
  `E_IMAGE_INPUT`.
- **Quality is JPEG and WebP only.** Passing it with PNG, which is always
  lossless, rejects. JPEG always drops transparency.
- **Outputs have a size cap.** 25 megapixels and 10,000 pixels per side
  at most. Resize in the same call to bring a large source under it.
- **Web results need releasing.** Blob URLs are not garbage collected;
  call `URL.revokeObjectURL` when finished with one.

## Examples

### Make an upload thumbnail

```tsx examples/native/thumbnail.tsx
import { One } from 'one'

export async function thumbnail(photoUri: string) {
  const small = await One.ImageManipulator.transform(photoUri, {
    resize: { width: 400 },
    format: 'jpeg',
    quality: 0.7,
  })
  const bytes = await (await fetch(small.uri)).arrayBuffer()
  await One.FileSystem.delete(small.uri)
  return bytes
}
```

Giving only the width keeps the aspect ratio. The cached file is read
once for the upload bytes, then deleted.

### Straighten a photo for the library

```tsx examples/native/replaceWithUpright.tsx
import { One } from 'one'

export async function replaceWithUpright(identifier: string, photoUri: string) {
  const edited = await One.ImageManipulator.transform(photoUri, {
    rotate: 90,
    format: 'jpeg',
  })
  await One.PhotoLibrary.replaceImageContent(identifier, edited.uri)
  await One.FileSystem.delete(edited.uri)
}
```

Library replacement needs upright JPEG pixels rather than orientation
metadata, which is what a transform writes. The cache file is deleted
once Photos has the new content.

### Crop a square avatar

```tsx examples/native/avatar.tsx
import { One } from 'one'

export async function avatar(photoUri: string, side: number) {
  const output = await One.ImageManipulator.transform(photoUri, {
    crop: { x: 0, y: 0, width: side, height: side },
    resize: { width: 256, height: 256 },
    format: 'png',
  })
  return output.uri
}
```

The square crop runs before the resize, so the result is an exact
256-pixel square without distortion. PNG keeps transparency for avatars
with soft or shaped edges.
