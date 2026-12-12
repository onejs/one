---
title: Camera effects and background frame processing
description: Build a live highlight warning on iOS and Android with a camera shader and a JavaScript worker that counts bright pixels.
---

Point the camera at a sunny window. Diagonal stripes show you **where** the picture is close to white. A meter below the preview tells you **how much** of the frame is bright. Move away from the window and watch both change.

Use a [camera preview](native/camera.md) inside `UI.ShaderEffect` for the stripes. The GPU can color every pixel as the preview moves. Use a [background function](native/background-computation.md) for the meter. It reads a small copy of the camera image and sends one number back to React.

## Ask for camera access

Add a usage description under `native.app` in your One config, then rebuild the native app. One uses it for the iOS permission prompt and adds the camera permission on Android.

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: { name: 'LightMeter' },
  native: {
    app: {
      imagePicker: { camera: 'Show bright areas in the camera preview.' },
    },
  },
} satisfies OneProjectOptions
```

## Measure the frame in a worker

Create `lib/highlights.ts`. The first statement tells One to run this exported function in a worker. Each pixel has red, green, blue and alpha bytes. Start each row at `y * bytesPerRow` so any padding at the end of a row stays out of the count.

```ts fileName=lib/highlights.ts
import type { CameraFrame } from 'one'

export async function brightPercent(frame: CameraFrame): Promise<number> {
  'use background'
  const { data, width, height, bytesPerRow } = frame
  let bright = 0
  for (let y = 0; y < height; y++) {
    for (let x = 0; x < width; x++) {
      const i = y * bytesPerRow + x * 4
      const light = 0.2126 * data[i] + 0.7152 * data[i + 1] + 0.0722 * data[i + 2]
      if (light >= 0.95 * 255) bright++
    }
  }
  return Math.round(100 * bright / (width * height))
}
```

The weighted sum estimates perceived brightness. A cutoff of 95% flags pixels close to white. This is a visual aid. It can't tell you whether the camera sensor clipped a color channel.

## Draw stripes on the preview

In `routes/index.tsx`, ask for permission when the user taps the button. Once they grant access, mount the camera and pass the exported function directly to `frameProcessor`.

The shader reads the camera at each preview position with `sample_content(uv)`. Its color channels range from 0 to 1, so the same cutoff here is `0.95`. Adding the two coordinates makes diagonal lines. The fractional part repeats the pattern across the view.

```tsx fileName=routes/index.tsx
import { useState } from 'react'
import { One } from 'one'
import * as UI from 'one/ui'
import { brightPercent } from '../lib/highlights'

const stripes = `
  fn shade(uv: vec2f) -> vec4f {
    let pixel = sample_content(uv);
    let light = dot(pixel.rgb, vec3f(0.2126, 0.7152, 0.0722));
    let stripe = fract((uv.x + uv.y) * 30.0);
    if (light >= 0.95 && stripe < 0.5) {
      return vec4f(1.0, 0.35, 0.0, 1.0);
    }
    return pixel;
  }
`

export default function LightMeter() {
  const [active, setActive] = useState(false)
  const [denied, setDenied] = useState(false)
  const [state, setState] = useState('inactive')
  const [percent, setPercent] = useState<number>()

  async function start() {
    const permission = await One.ImagePicker.requestCameraPermissions()
    setDenied(!permission.granted)
    setActive(permission.granted)
  }

  if (!active) {
    return (
      <div>
        <button type="button" onClick={start}>Start camera</button>
        {denied && <p>Allow camera access in Settings, then try again.</p>}
      </div>
    )
  }

  return (
    <div>
      <UI.ShaderEffect source={stripes} style={{ width: '100%', height: 360 }}>
        <UI.Camera
          style={{ width: '100%', height: '100%' }}
          codeTypes={[]}
          frameProcessor={brightPercent}
          frameWidth={160}
          onFrameResult={setPercent}
          onStateChange={setState}
        />
      </UI.ShaderEffect>
      <p>{state !== 'ready' ? `Camera: ${state}` :
        percent === undefined ? 'Measuring…' : `${percent}% near white`}</p>
      <button type="button" onClick={() => {
        setActive(false)
        setPercent(undefined)
      }}>Stop camera</button>
    </div>
  )
}
```

Run this on an iPhone, iPad or Android device. Cover the lens and the meter should drop toward zero. Aim at a bright white surface and the orange stripes should appear. Tap **Stop camera** to unmount the preview and release the camera.

## What the meter sees

- **Original pixels.** The worker reads the camera image before the shader adds stripes. Photos and recordings also keep the original image. To include stripes in a saved image, you would need to process that image separately.
- **A smaller frame.** `frameWidth={160}` keeps the aspect ratio and limits the work per frame. The preview can crop the image to fill its bounds, so the meter can count bright areas outside the visible crop.
- **One frame at a time.** While the worker is busy, the camera skips frames for that worker. Use `frame.timestamp` in microseconds for timing. The camera can reuse `frame.data` when the promise settles, so copy any bytes you keep.
- **A small result.** Return `undefined` to skip an update when there's nothing to report. For an effect that only changes the preview, you can omit the worker and use the shader alone.
