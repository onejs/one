---
title: ImagePicker
description: Let people pick photos and videos from their library or take new ones with the system camera
---

`One.ImagePicker` opens the system's own screens for choosing media: the
photo picker for the library, and the camera for a new photo or video. Your
app gets back copies it can read, upload, or show.

The library needs no permission, because the system picker runs outside
your app and hands over only what people choose. The camera needs the
camera permission. For a live preview inside your own layout, use
[Camera preview](camera.md) instead.

## Usage

```tsx examples/native/AvatarPicker.tsx
import { useState } from 'react'
import { One } from 'one'

export function AvatarPicker() {
  const [uri, setUri] = useState<string | null>(null)
  return (
    <div>
      {uri && <img src={uri} style={{ width: 96, height: 96, borderRadius: 48 }}  alt="" />}
      <button type="button" onClick={async () => {
          const result = await One.ImagePicker.launchLibrary({ quality: 0.8 })
          if (!result.canceled) setUri(result.assets[0].uri)
        }}>Choose photo</button>
    </div>
  )
}
```

To use the camera, give the usage text in your app config. The
microphone line is needed only to record video on iOS:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: { name: 'MyApp' },
  native: {
    app: {
      imagePicker: {
        camera: 'Take a profile photo.',
        microphone: 'Record videos with sound.',
      },
    },
  },
} satisfies OneProjectOptions
```

## How it works

**The library on iOS.** `launchLibrary` presents `PHPickerViewController`
filtered to images, videos, or both, keeping the order people tapped. It
asks for the most compatible version of each file, so HEIC photos arrive
as JPEG. The picker closes first, then One copies each file, so a slow
copy never looks like a frozen picker.

**The library on Android.** Android 13 and later open the system photo
picker, where a `selectionLimit` of 0 means the picker's own maximum.
Earlier versions open the documents picker filtered to the same media
types.

**The camera.** `launchCamera` opens `UIImagePickerController` on iOS and
the device's camera app on Android. It takes a photo unless `mediaTypes`
is only `'videos'`, in which case it records one video. On iOS the first
launch asks for the camera permission, and a denied permission resolves
`{ canceled: true, assets: null }`, the same as backing out; read
`getCameraPermissions` when the difference matters. On Android
`launchCamera` never prompts: without the permission it rejects with
`E_IMAGE_PICKER_PERMISSION`, so call `requestCameraPermissions` first.

**Copies, not originals.** Every result is a copy in the app's cache
folder, returned as a `file://` URI. You can read, upload, or move it
without photo library access, and the original stays untouched.

**Cropping.** On iOS, `allowsEditing` shows the system's square crop
screen after one image is picked or taken. Android rejects
`allowsEditing` with `E_IMAGE_PICKER_UNSUPPORTED`.

**Quality.** `quality` below 1 re-encodes images as JPEG at that quality:
on iOS every image except PNG and BMP, on Android only JPEG images. Videos from the library are
never re-encoded; for the camera, `videoQuality` sets the recording
quality.

**Web.** Both calls open a hidden file input. `launchCamera` adds
`capture="environment"`, which opens the camera on phones and a file dialog
on desktops. Results are blob URLs, and `quality` below 1 re-encodes through
a canvas. Permission calls always read granted.

## API reference

| Function | Resolves |
| --- | --- |
| launchLibrary(options?) | The picked assets, or canceled |
| launchCamera(options?) | One captured asset, or canceled |
| getCameraPermissions() | The status, without asking |
| requestCameraPermissions() | The status, asking if undecided |

<PropsTable
  title="ImagePickerOptions"
  source="image-picker/types.ts#ImagePickerOptions"
  data={[
    {
      "name": "mediaTypes",
      "type": "ImagePickerMediaType | ImagePickerMediaType[]",
      "default": "\"images\"",
      "description": "images, videos, or both."
    },
    {
      "name": "selectionLimit",
      "type": "number",
      "default": "1",
      "description": "The most assets to pick. 0 is the system maximum. The camera takes one."
    },
    {
      "name": "allowsEditing",
      "type": "boolean",
      "default": "false",
      "description": "Show the iOS square crop screen. One image only. Rejects on Android."
    },
    {
      "name": "aspect",
      "type": "[number, number]",
      "description": "Crop aspect as [x, y]. Validated, but no current crop screen uses it."
    },
    {
      "name": "quality",
      "type": "number",
      "default": "1",
      "description": "JPEG quality from 0 to 1. Images only."
    },
    {
      "name": "videoMaxDuration",
      "type": "number",
      "default": "0",
      "description": "Longest camera video, in seconds. 0 is no limit."
    },
    {
      "name": "videoQuality",
      "type": "ImagePickerVideoQuality",
      "default": "\"high\"",
      "description": "high, medium, or low, for camera video."
    }
  ]}
/>

<PropsTable
  title="ImagePickerAsset"
  source="image-picker/types.ts#ImagePickerAsset"
  data={[
    {
      "name": "uri",
      "type": "string",
      "description": "The file URI of the copy."
    },
    {
      "name": "width",
      "type": "number",
      "description": "Width in pixels as displayed, or 0 if unknown."
    },
    {
      "name": "height",
      "type": "number",
      "description": "Height in pixels as displayed, or 0 if unknown."
    },
    {
      "name": "mimeType",
      "type": "string",
      "description": "The file type, when known."
    },
    {
      "name": "fileName",
      "type": "string",
      "description": "The original file name, when known."
    },
    {
      "name": "fileSize",
      "type": "number",
      "description": "The size of the copy in bytes."
    },
    {
      "name": "duration",
      "type": "number",
      "description": "Video length in milliseconds."
    },
    {
      "name": "type",
      "type": "ImagePickerAssetType",
      "description": "image or video."
    }
  ]}
/>

A result is `{ canceled: false, assets }` or `{ canceled: true, assets: null }`.
A permission response has `status` (`granted`, `denied`, or `undetermined`),
`granted`, and `canAskAgain`.

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Library | Photo picker | Photo picker | File dialog |
| Camera | System camera | Camera app | Phone camera |
| Crop | Square | Rejects | None |
| Camera video quality | High, medium, low | High or low | Browser's |
| Results | Cache files | Cache files | Blob URLs |

## Limits and gotchas

- **One picker at a time.** A second launch while one is open rejects:
  with `E_IMAGE_PICKER_FAILED` on iOS, and with `E_MEDIA_PICKER_BUSY` on
  Android, where a document pick also counts. Disable the button until the
  first call settles.
- **A missing usage string fails.** On iOS, without `imagePicker.camera`,
  `launchCamera` rejects with a message that names the setting, and
  camera video also needs `imagePicker.microphone`, since the recording
  has sound. On Android the permission is never granted without it.
- **Ask before the camera on Android.** Call `requestCameraPermissions`,
  and send people to Settings when `canAskAgain` is false.
- **Bad options throw at once.** Cropping with more than one pick or with
  video, an `aspect` that is not two positive numbers, and a `quality`
  outside 0 to 1 throw before any screen opens.
- **Caches can be cleared.** The system can remove the copies when space
  runs low. Upload them or move them with
  [File System](file-system.md) if you need them later.
- **Web URLs live with the page.** Blob URLs stop working after a reload,
  and the web file dialog has no crop screen, so `allowsEditing` and
  `aspect` change nothing there.

## Examples

### Pick several photos for an upload

```tsx examples/native/pickAndUpload.tsx
import { One } from 'one'

export async function pickAndUpload(upload: (form: FormData) => Promise<void>) {
  const result = await One.ImagePicker.launchLibrary({ selectionLimit: 5, quality: 0.7 })
  if (result.canceled) return 0
  const form = new FormData()
  for (const asset of result.assets) {
    const blob = await (await fetch(asset.uri)).blob()
    form.append('photos', blob, asset.fileName ?? 'photo.jpg')
  }
  await upload(form)
  return result.assets.length
}
```

`fetch` reads the cache file on iOS and Android and the blob URL on web, so
one loop builds the upload on every platform.

### Take a photo, explaining a denial

```tsx examples/native/takePhoto.tsx
import { One } from 'one'

export async function takePhoto(onNeedsSettings: () => void) {
  const permission = await One.ImagePicker.requestCameraPermissions()
  if (!permission.granted) {
    if (!permission.canAskAgain) {
      onNeedsSettings()
    }
    return null
  }
  const result = await One.ImagePicker.launchCamera({ quality: 0.8 })
  return result.canceled ? null : result.assets[0]
}
```

Asking first is required on Android, and on iOS it separates a refusal
from backing out of the camera, which `launchCamera` alone reports the
same way.

### Record a short clip

```tsx examples/native/recordClip.tsx
import { One } from 'one'

export async function recordClip() {
  const result = await One.ImagePicker.launchCamera({
    mediaTypes: 'videos',
    videoMaxDuration: 15,
    videoQuality: 'medium',
  })
  if (result.canceled) return null
  const [clip] = result.assets
  return { uri: clip.uri, seconds: (clip.duration ?? 0) / 1000 }
}
```

The camera stops on its own at 15 seconds. `duration` is in milliseconds
and can be missing when the platform does not report it.
