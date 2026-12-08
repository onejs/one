---
title: "Profiler"
description: "Zero-overhead-when-off JSC sampling, React commit attribution, native phase timings, stall detection, and floating performance HUD via One.Profiler."
---

`One.Profiler` measures JavaScript execution, React commits, native layout/CSS/text/image phases, interaction spans, dropped frames, and main-thread stalls on one monotonic clock. It runs in both development and release iOS builds with zero runtime overhead when inactive.

## Usage

Start and stop a capture from code, read a live snapshot, or mount the floating HUD with `<One.Profiler.Overlay />`. The HUD is drawn in UIKit, so it causes no React commits.

```tsx fileName=components/PerfControls.tsx
import { One } from 'one'
import * as UI from 'one/ui'
import { useState } from 'react'

export function PerfControls() {
  const [hud, setHud] = useState(false)

  return (
    <div style={{ display: 'flex', gap: 10 }}>
      <UI.Button
        onClick={() => {
          One.Profiler.start({ durationMs: 5000, interactions: 'auto' })
        }}
      >
        Record 5s profile
      </UI.Button>

      <UI.Button onClick={() => setHud((v) => !v)}>
        {hud ? 'Hide HUD' : 'Show HUD'}
      </UI.Button>

      <One.Profiler.Overlay enabled={hud} position="top-right" />
    </div>
  )
}
```

## Capturing reports and telemetry

```ts fileName=lib/perf.ts
import { One } from 'one'

export function inspectSlowComponents() {
  const snap = One.Profiler.snapshot()
  return {
    fps: snap.fps,
    droppedFrames: snap.droppedFrames,
    topOffender: snap.topOffender,
    components: snap.topReactComponents,
    lastSpan: snap.lastSpan,
  }
}

export function stopCapture() {
  const report = One.Profiler.stop()
  if (!report) return null
  return {
    fps: report.fps,
    turnsOver16ms: report.turnsOver16ms,
    worstStall: report.worstStall,
    files: report.files, // { cpuprofile, trace, summary }
  }
}
```

Tag key interactive controls with `data-one-id="checkout-submit"` (or exclude noise with `data-one-ignore`) so interaction spans (`scroll`, `navigate`, `tap`, `type`, `sheet`) resolve to clear target names in `report.spans` and `snapshot.lastSpan`.

## Launch triggers

You can start a profile without changing app code:

| Trigger | Usage |
| --- | --- |
| Launch environment variables | `ONE_PROFILE=1`, `ONE_PROFILE_DURATION=5`, `ONE_PROFILE_OUT=/path`, `ONE_PROFILE_OVERLAY=1`. |
| iOS dev menu | Open the dev menu (four-finger tap, `Cmd+D` in simulator, or shake) and pick **Performance Profile** or **Performance Overlay**. |
| URL trigger | Open `<scheme>://__one_profiler/start?duration=5`. |

Each stopped profile writes three files reported under `report.files`: a V8 `.cpuprofile`, a Chrome Trace Event `.trace.json`, and a structured `.summary.json`.

## API reference

| Method / component | Signature | Description |
| --- | --- | --- |
| `start` | `(options?: OneProfilerStartOptions) => boolean` | Start sampling (`durationMs`, `interactions`, `sampleJs`, `react`, `telemetry`, `outputDir`, `prefix`). |
| `stop` | `(options?: { outputDir?; prefix? }) => OneProfileReport \| null` | Stop capture and write `.cpuprofile`, `.trace.json`, and `.summary.json`. |
| `isActive` | `() => boolean` | Whether a capture is running. |
| `snapshot` | `() => OneProfilerSnapshot` | Synchronous live metrics: `fps`, `droppedFrames`, `phases`, `topOffender`, `topReactComponents`, `interaction`, `lastSpan`. |
| `takeTelemetrySnapshot` | `() => Promise<OneProfilerTelemetrySnapshot \| null>` | A detailed snapshot including stalls, native stacks, and bridge calls. |
| `showOverlay` / `hideOverlay` / `toggleOverlay` | `(options?: { position?; expanded? }) => boolean` | Show, hide or toggle the floating HUD. |
| `Overlay` | `<One.Profiler.Overlay enabled? position? expanded? />` | Shows the HUD while mounted with `enabled`. |

### Measured native phases

`jsTaskMs`, `reactCommitMs`, `mountMs`, `layoutMs`, `cssMs`, `textMs`, `markdownMs`, `imageMs`, `caCommitMs`, `tableMs`, `scrollMs`, `inputMs`, `drawingMs`, and `otherMs`.

## Platform differences

| Capability | iOS | macOS | Android | Linux | Web |
| --- | --- | --- | --- | --- | --- |
| Native profiler & HUD | Yes (dev and release) | No-op | No-op | No-op | Safe no-op (use Web Dev Tools) |

## Related

- [Dev tools, profiling, and concurrency](../dev-tools.md)
- [Background work (`'use background'`)](background-computation.md)
