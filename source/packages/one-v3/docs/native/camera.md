---
title: Camera preview
description: A live camera view that takes pictures and scans QR codes and barcodes on iOS, Android and the web
platforms: iOS, Android, Web
---

`UI.Camera` shows a live camera preview inside your layout, takes pictures
from it, and reports the QR codes and barcodes it sees. iOS uses an
`AVCaptureSession` with Vision scanning. Android uses CameraX with ML Kit.
On the web, the preview is a `<video>` from `getUserMedia`, with scanning
where the browser provides `BarcodeDetector`. macOS, Linux and Windows report
`unsupported`.

Use it when the camera belongs inside your screen: a custom shutter, an
overlay, scanning tickets or product codes. To let people take a photo in
the system camera instead, use [Image Picker](image-picker.md).

## Usage

Declare why you use the camera in your app config before prebuild. This
writes the iOS usage text and adds Android's `CAMERA` permission:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: { name: 'MyApp' },
  native: {
    app: {
      imagePicker: { camera: 'Scan tickets at the door.' },
    },
  },
} satisfies OneProjectOptions
```

Then ask for permission and turn the view on:

```tsx
import { useState } from 'react'
import { One } from 'one'
import * as UI from 'one/ui'

function TicketScanner({ onTicket }: { onTicket: (code: string) => void }) {
  const [active, setActive] = useState(false)
  return (
    <div style={{ flex: 1 }}>
      <UI.Camera
        style={{ flex: 1 }}
        active={active}
        codeTypes={['qr']}
        onCodeScanned={({ data }) => {
          setActive(false)
          onTicket(data)
        }}
      />
      <button type="button" onClick={async () => {
          const permission = await One.ImagePicker.requestCameraPermissions()
          if (permission.granted) setActive(true)
        }}>Scan</button>
    </div>
  )
}
```

The view never asks for permission itself, so the button asks first and
turns scanning on only after a yes.

To take a picture, hold a ref and call `takePicture` once the view reports
`ready`:

```tsx
import { useRef, useState } from 'react'
import { type CameraHandle } from 'one'
import * as UI from 'one/ui'

function ProfilePhoto() {
  const camera = useRef<CameraHandle>(null)
  const [ready, setReady] = useState(false)
  const [photo, setPhoto] = useState<string>()
  return (
    <div style={{ flex: 1 }}>
      <UI.Camera
        ref={camera}
        style={{ flex: 1 }}
        facing="front"
        codeTypes={[]}
        onStateChange={(state) => setReady(state === 'ready')}
      />
      <button type="button" disabled={!ready}
        onClick={async () => {
          const picture = await camera.current?.takePicture({ quality: 0.8 })
          if (picture) setPhoto(picture.uri)
        }}>Take photo</button>
      {photo ? <img src={photo} style={{ width: 96, height: 96 }}  alt="" /> : null}
    </div>
  )
}
```

## How it works

**Starting.** The camera runs only while `active` is true, the view is on
screen, and the app is in the foreground. When all three hold and
permission is granted, the view starts a session on the wide-angle camera
facing the way `facing` says, fills its bounds with the preview, cropping
to keep the aspect ratio, and reports `ready`.

**Scanning.** The native camera uses the same stream for analysis and shader
effects. Scanning skips frames while the detector is busy, and the camera
deduplicates repeated detections. When available, `bounds` gives the code's
rectangle in the camera view's local coordinates. Turning the view off and on
allows the same code to be delivered again.

**Taking pictures.** `takePicture` captures a JPEG from the running
session, writes it to the app's cache directory under `Camera/`, and
resolves with its file URI and upright size. The image is turned upright
for the way the phone is held. `flash` applies to each picture; `quality`
runs from 0 to 1 and sets JPEG compression. Ask for `base64` only when you
need the bytes in JavaScript, since it copies the whole image across.

**Torch and zoom.** `torch` keeps the light on while the camera runs.
`zoom` runs from 0, no zoom, to 1, the camera's maximum. Pass a `one/values`
value to animate native zoom through the same prop. Changing `flash`, `torch`,
or `zoom` adjusts the running camera without restarting it.

**Session settings.** On iOS and Android, `fps` selects the closest supported
frame rate. Use `hdr` and `stabilization` to request those modes where the
camera supports them. Changing these settings, `facing`, or `codeTypes`
reconfigures the active session. Duplicate code types are removed before they
reach native code, and an unknown one throws.

**Stopping.** Setting `active` to false, unmounting, or leaving the window
releases the camera. On iOS, going to the background releases it too, and
the view starts again when the app becomes active, which is also when it
notices a permission granted in the system prompt or Settings. On Android,
CameraX follows the activity's lifecycle, pausing in the background and
resuming in the foreground.

**Interruptions on iOS.** When another app or a call takes the camera, the
view reports `inactive` and restarts once the interruption ends. If the
media services reset, it restarts; any other runtime error reports `failed`.

## Shade the live preview

Build a [live highlight warning](../guides-camera-effects.md) that marks bright areas with a shader and measures them in a JavaScript worker.

Place the camera inside `UI.ShaderEffect` and sample it with
`sample_content(uv)`. iOS and Android can sample the live camera on the GPU.
The shader changes the preview. Photos still come from the camera session.

```tsx fileName=components/TintedCamera.tsx
import * as UI from 'one/ui'

export function TintedCamera() {
  return (
    <UI.ShaderEffect
      style={{ width: '100%', height: 320 }}
      source={`
        fn shade(uv: vec2f) -> vec4f {
          let frame = sample_content(uv);
          return vec4f(frame.rgb * vec3f(0.8, 0.9, 1.0), frame.a);
        }
      `}
    >
      <UI.Camera style={{ width: '100%', height: '100%' }} codeTypes={[]} />
    </UI.ShaderEffect>
  )
}
```

## Record video

Call `startRecording()` on your `CameraHandle` once the camera reports
`ready`. It resolves with the take once recording starts. Await `stopRecording()`
or the take's `finished` to receive the file URI, duration in seconds, and
upright width and height in pixels. `finished` also settles when the camera ends
the take by itself, such as when the app leaves the foreground or iOS interrupts
the camera, and a later `stopRecording()` returns the same result. On iOS and Android the file is in the
app's cache directory; on the web it is a blob URL recorded with
`MediaRecorder`. Recording uses the camera's own frames, so a `ShaderEffect`
changes only the preview, not the file. On Android you can take still
pictures between recordings.

```ts fileName=recordClip.ts
import type { CameraHandle } from 'one'

async function recordClip(camera: CameraHandle, done: Promise<void>) {
  const take = await camera.startRecording()
  await Promise.race([done, take.finished])
  return camera.stopRecording()
}
```

Recording is silent by default. To include audio, set `native.app.audio.microphone`
in your app config and pass `{ audio: true }` to `startRecording()`. On Android,
grant microphone permission before starting; the web asks for the microphone
when recording starts. Move recordings you want to keep out of the app's
cache directory.

## Process frames in JavaScript

Pass a ['use background'](background-computation.md) function as
`frameProcessor` to read the camera's pixels off the app thread, for card
detection, light meters or a small model. The camera hands it a copy of the
latest frame, scaled to `frameWidth` pixels wide with the camera's aspect ratio,
as RGBA bytes. Whatever it returns reaches `onFrameResult` on the app thread.

```ts fileName=lib/card.ts
import type { CameraFrame } from 'one'
import { findCardCorners } from './vision'

export type Card = { corners: [number, number][]; sharp: boolean }

export async function findCard(frame: CameraFrame): Promise<Card | undefined> {
  'use background'
  const corners = findCardCorners(frame.data, frame.width, frame.height, frame.bytesPerRow)
  if (!corners) return undefined
  return { corners, sharp: corners.every(([x, y]) => x > 0.05 && y > 0.05) }
}
```

```tsx fileName=routes/scan.tsx
import { useState } from 'react'
import * as UI from 'one/ui'
import { findCard, type Card } from '../lib/card'

export default function Scan() {
  const [card, setCard] = useState<Card>()
  return (
    <UI.Camera
      style={{ flex: 1 }}
      frameProcessor={findCard}
      frameWidth={360}
      onFrameResult={setCard}
    />
  )
}
```

The processor runs in its own background worker and takes one frame at a
time. Frames that arrive while it is busy are dropped, never queued, so it
always sees the newest frame and never falls behind the preview. The preview,
shader effects and code scanning keep the camera's full rate whatever the
processor costs. Return `undefined` when nothing changed: the app thread then
does no work for that frame. `onFrameResult`'s type follows what the
processor returns.

`frame.data` is valid until the processor's promise settles, because the next
frame reuses its bytes. Copy what you keep. `timestamp` is the frame's
presentation time in microseconds, as on the web's `VideoFrame`, so the gap
between two processed frames shows how many were dropped. Results are in the
full camera image's coordinates; the preview crops that image to fill the view,
so map them before drawing over the preview.

To drive a shader rather than React state, set a `one/values` value in
`onFrameResult` and pass it to `ShaderEffect` `uniforms`. That is one small
call for each result, not one for each preview frame.

## API reference

<PropsTable
  title="CameraProps"
  source="camera/types.ts#CameraProps"
  data={[
    {
      "name": "active",
      "type": "boolean",
      "default": "true",
      "description": "Run the camera and scanning."
    },
    {
      "name": "facing",
      "type": "CameraFacing",
      "default": "\"back\"",
      "description": "back or front."
    },
    {
      "name": "codeTypes",
      "type": "readonly CameraCodeType[]",
      "default": "[\"qr\"]",
      "description": "The codes to scan. Empty shows the preview only."
    },
    {
      "name": "flash",
      "type": "CameraFlashMode",
      "default": "\"off\"",
      "description": "Flash for each picture: off, on, or auto."
    },
    {
      "name": "torch",
      "type": "boolean",
      "default": "false",
      "description": "Keep the light on while the camera runs."
    },
    {
      "name": "zoom",
      "type": "number | Value<number>",
      "default": "0",
      "description": "From 0, no zoom, to 1, the maximum."
    },
    {
      "name": "fps",
      "type": "number",
      "description": "Requested native frame rate. The camera chooses the nearest supported rate."
    },
    {
      "name": "hdr",
      "type": "boolean",
      "default": "false",
      "description": "Request HDR on a supported native camera."
    },
    {
      "name": "stabilization",
      "type": "'off' | 'standard' | 'cinematic'",
      "default": "'off'",
      "description": "Request a native camera stabilization mode."
    },
    {
      "name": "onStateChange",
      "type": "(state: CameraState) => void",
      "description": "Called when the camera state changes."
    },
    {
      "name": "onCodeScanned",
      "type": "(code: CameraCode) => void",
      "description": "Called with each code found."
    },
    {
      "name": "frameProcessor",
      "type": "(frame: CameraFrame) => Promise<Result | undefined>",
      "description": "A 'use background' function that reads each frame it is free for."
    },
    {
      "name": "frameWidth",
      "type": "number",
      "default": "480",
      "description": "Width of the frame handed to frameProcessor. Height keeps the camera's aspect ratio."
    },
    {
      "name": "onFrameResult",
      "type": "(result: Result) => void",
      "description": "Called on the app thread with what frameProcessor returns, except undefined."
    }
  ]}
/>

<PropsTable
  title="CameraFrame"
  source="camera/types.ts#CameraFrame"
  data={[
    {
      "name": "width",
      "type": "number",
      "description": "Width in pixels, frameWidth."
    },
    {
      "name": "height",
      "type": "number",
      "description": "Height in pixels."
    },
    {
      "name": "format",
      "type": "'RGBA'",
      "description": "Four bytes for each pixel."
    },
    {
      "name": "bytesPerRow",
      "type": "number",
      "description": "Bytes from one row to the next."
    },
    {
      "name": "data",
      "type": "Uint8Array",
      "description": "The pixels, valid until the processor's promise settles."
    },
    {
      "name": "timestamp",
      "type": "number",
      "description": "Presentation time in microseconds."
    }
  ]}
/>

<PropsTable
  title="CameraCode"
  source="camera/types.ts#CameraCode"
  data={[
    {
      "name": "type",
      "type": "CameraCodeType",
      "description": "Which kind of code it is."
    },
    {
      "name": "data",
      "type": "string",
      "description": "The decoded text."
    },
    {
      "name": "bounds",
      "type": "{ x: number; y: number; width: number; height: number } | undefined",
      "description": "The code rectangle in camera view coordinates, when available."
    }
  ]}
/>

<PropsTable
  title="CameraHandle"
  source="camera/types.ts#CameraHandle"
  data={[
    {
      "name": "takePicture",
      "type": "(options?: CameraPictureOptions) => Promise<CameraCapturedPicture>",
      "description": "Take a picture from the running camera."
    },
    {
      "name": "startRecording",
      "type": "(options?: CameraRecordingOptions) => Promise<CameraTake>",
      "description": "Start recording video and return the take. Audio defaults to false."
    },
    {
      "name": "stopRecording",
      "type": "() => Promise<CameraRecording>",
      "description": "Finish recording and return the video file URI, duration, and dimensions."
    }
  ]}
/>

<PropsTable
  title="CameraTake"
  source="camera/types.ts#CameraTake"
  data={[
    {
      "name": "finished",
      "type": "Promise<CameraRecording>",
      "description": "Settles once with the video, or rejects with a capture error, when stopRecording() or the camera ends the take."
    }
  ]}
/>

<PropsTable
  title="CameraPictureOptions"
  source="camera/types.ts#CameraPictureOptions"
  data={[
    {
      "name": "quality",
      "type": "number",
      "default": "1",
      "description": "JPEG quality from 0 to 1."
    },
    {
      "name": "base64",
      "type": "boolean",
      "default": "false",
      "description": "Also return the image as base64."
    }
  ]}
/>

<PropsTable
  title="CameraCapturedPicture"
  source="camera/types.ts#CameraCapturedPicture"
  data={[
    {
      "name": "uri",
      "type": "string",
      "description": "A file URI in the cache directory."
    },
    {
      "name": "width",
      "type": "number",
      "description": "Upright width in pixels."
    },
    {
      "name": "height",
      "type": "number",
      "description": "Upright height in pixels."
    },
    {
      "name": "format",
      "type": "'jpg'",
      "description": "The image format."
    },
    {
      "name": "base64",
      "type": "string",
      "description": "The JPEG as base64, when asked for."
    }
  ]}
/>

`takePicture` rejects with a `code`:

| Code | Means |
| --- | --- |
| E_CAMERA_NOT_READY | The view is not `ready`: off, no permission, or no camera |
| E_CAMERA_INACTIVE | The camera stopped or restarted before the picture finished |
| E_CAMERA_CAPTURE | The camera failed to produce an image |
| E_CAMERA_UNMOUNTED | The view unmounted first |

`CameraCodeType` is `qr`, `ean13`, `ean8`, `upce`, `code128`, `code39`,
`code93`, `pdf417`, `aztec`, or `dataMatrix`. The view also takes the shared
view props: `style`, `id`, `role`, `aria-*`, `data-testid`, `onLayout`, and
the rest.

| State | Means |
| --- | --- |
| inactive | Off, off screen, or interrupted |
| permission-required | Camera permission is not granted |
| unavailable | No camera faces that way |
| ready | Previewing, scanning, and able to take pictures |
| unsupported | None of the code types can be read |
| failed | The camera could not start |

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Engine | AVFoundation and Vision | CameraX and ML Kit | MediaDevices and BarcodeDetector |
| Picture encoding | Camera JPEG as captured | Decoded, turned upright, re-encoded | Canvas JPEG as a blob URL |
| Repeated code | Deduplicated | Deduplicated | Once in a row |
| In background | Stops, then restarts | Paused | Browser manages the video stream |
| Permission granted later | Notices on return | Needs a new start | Needs a new start |
| First state when off | Inactive | None | Inactive |
| Frame processor input | Camera frames scaled on the GPU | Camera analysis frames | Track frames in the worker; Firefox posts each frame from the page |

## Limits and gotchas

- **Restart after granting on Android.** Android rechecks permission only
  when the view starts. If it reported `permission-required`, set `active`
  to false and back to true once permission is granted.
- **Ask for permission first.** The view reports `permission-required` and
  shows nothing until permission is granted. `getCameraPermissions` reads
  the status without prompting.
- **Web needs a secure page.** Browsers open the camera only over HTTPS or on
  localhost, and `flash` has no effect there.
- **A frame processor is a `'use background'` function.** Passing any other
  function throws a `TypeError` when the camera renders. It starts once the
  camera reports `ready` and stops when the camera unmounts or the processor
  or `frameWidth` changes.
- **Simulators have no camera.** The iOS simulator reports `unavailable`,
  and `takePicture` rejects with `E_CAMERA_NOT_READY`. Test scanning and
  pictures on a device or an Android emulator with an emulated camera.
- **Clean up pictures you keep.** Pictures land in the cache directory,
  which the system may clear. Move one you keep with
  [File System](file-system.md).
- **Keep the preview on screen.** A view that leaves the window releases
  the camera, so a scanner inside a tab you navigate away from stops until
  you come back.

## Examples

### Show the state while scanning

```tsx
import { useState } from 'react'
import * as UI from 'one/ui'

type CameraState = 'inactive' | 'permission-required' | 'unavailable' | 'ready' | 'unsupported' | 'failed'

const messages: Record<CameraState, string> = {
  inactive: 'Camera off',
  'permission-required': 'Allow camera access in Settings',
  unavailable: 'No camera found',
  ready: 'Point at a code',
  unsupported: 'This camera cannot read these codes',
  failed: 'The camera could not start',
}

function ScannerWithStatus({ onCode }: { onCode: (data: string) => void }) {
  const [state, setState] = useState<CameraState>('inactive')
  return (
    <div style={{ flex: 1 }}>
      <UI.Camera style={{ flex: 1 }} onStateChange={setState} onCodeScanned={({ data }) => onCode(data)} />
      <span>{messages[state]}</span>
    </div>
  )
}
```

Every state gets a message, so people always know why they see no preview.

### Scan product barcodes with the front camera

```tsx
import { useState } from 'react'
import * as UI from 'one/ui'

function ProductScanner({ onProduct }: { onProduct: (code: string) => void }) {
  const [facing, setFacing] = useState<'back' | 'front'>('back')
  return (
    <div style={{ flex: 1 }}>
      <UI.Camera
        style={{ flex: 1 }}
        facing={facing}
        codeTypes={['ean13', 'ean8', 'upce']}
        onCodeScanned={({ type, data }) => onProduct(`${type}:${data}`)}
      />
      <button type="button" onClick={() => setFacing(facing === 'back' ? 'front' : 'back')}>Flip camera</button>
    </div>
  )
}
```

Limiting `codeTypes` to retail barcodes keeps the scanner from firing on
nearby QR codes. Changing `facing` restarts the session on the other
camera.
