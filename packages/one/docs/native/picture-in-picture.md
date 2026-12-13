---
title: Picture in Picture
description: Float any view in the system picture in picture window on iOS and Android
---

`UI.PictureInPicture` floats its children in the system picture in
picture window, where they keep updating while people use other apps. It
works for any view, not only video: a live score, a timer, a call, a
delivery map.

On iOS it uses `AVPictureInPictureController` with a sample buffer layer as
the content source. On web the children render inline and the window never
opens. On Android the activity enters picture in picture and the window
shows only the children. macOS and Linux have no implementation:
`UI.PictureInPicture` is missing there.

## Usage

Turn the capability on in `one.config.ts`, then rebuild your native binary:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  native: { app: { pictureInPicture: true } },
} satisfies OneProjectOptions
```

Then wrap the content and give it a size. The window takes its aspect ratio.

```tsx
import { useState } from 'react'
import * as UI from 'one/ui'

function LiveScore() {
  const [active, setActive] = useState(false)
  return (
    <UI.PictureInPicture
      style={{ width: '100%', aspectRatio: 16 / 9 }}
      active={active}
      autoEnter
      onActiveChange={setActive}
    >
      <Scoreboard />
    </UI.PictureInPicture>
  )
}
```

`autoEnter` opens the window when people leave the app. `onActiveChange`
keeps `active` in step with what the system does.

## How it works

**Config.** `pictureInPicture: true` makes prebuild add the `audio` background
mode on iOS, which keeps the app running while the window is up, and marks
the Android activity as supporting picture in picture.

**iOS.** The system window shows a video layer, not views, so One turns your
views into frames. About 30 times a second, a timer renders the component's children into
a pixel buffer with Core Animation and queues it on an
`AVSampleBufferDisplayLayer`. Frames are drawn only while the window is up,
plus one just before the app goes to the background, so an automatic start
opens on current content. The window has no backdrop, so transparent areas
show the component's background color, or the system background when it has
none. The content is reported as live, so the window hides its scrubber and
skip buttons.

Picture in picture opens only with a playback audio session, so the component
sets the session to playback with mixing and activates it, which leaves any
audio already playing alone.

**Android.** Android's window shows the whole activity, scaled down, so
while it is up the component moves its children into a full-window layer
above the app, keeping their state, and moves them back when it closes. The
window's aspect ratio follows the component's layout box, clamped to the
1:2.39 to 2.39:1 range Android allows, and `autoEnter` maps to entering on
the way to the background.

**Ending.** Returning to the app ends picture in picture and the content is
back inline. Setting `active` to false ends it too, by stopping the
controller.

## API reference

<PropsTable
  title="UI.PictureInPicture"
  source="ui/PictureInPicture.native.tsx#PictureInPictureProps"
  data={[
    {
      "name": "children",
      "type": "ReactNode",
      "description": "The content, shown inline and in the window."
    },
    {
      "name": "active",
      "type": "boolean",
      "default": "false",
      "description": "Asks for the window. Acted on when it changes."
    },
    {
      "name": "autoEnter",
      "type": "boolean",
      "default": "false",
      "description": "Open the window when the app goes to the background."
    },
    {
      "name": "onActiveChange",
      "type": "(active: boolean) => void",
      "description": "Every real transition, including ones the system makes."
    }
  ]}
/>

The component also takes `View` props. `style` sets the inline size and the
window's aspect ratio.

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Window | Frames of the children, about 30 a second | The activity, showing only the children | Never opens; children render inline |
| Aspect ratio | The component's layout box | The layout box, clamped to 1:2.39 to 2.39:1 | |
| `autoEnter` | Controller setting | Enters on the way to the background | |

## Limits and gotchas

- **`active` is a request.** The component acts when the value changes, and
  the system can open or close the window on its own. Feed `onActiveChange`
  back into `active`, or a later `true` will not register as a change.
- **Size it.** The window's aspect ratio comes from the component's layout
  box, so a zero sized component has nothing to show.
- **iOS draws through Core Animation.** Each frame is the layer tree rendered
  to a bitmap, and not every kind of layer renders that way. Check video
  players and GPU canvases on a device before relying on them in the window.
- **iOS changes the audio session.** It is set to playback with mixing when
  the controller is created. If your app manages its own audio session, set it
  up after this component mounts.
- **iOS has not been checked on a physical iPhone.** The iPhone simulator has
  no picture in picture window, so treat the iOS path as preview until it is.

## Examples

### Offer a button to pop out

```tsx
import { useState } from 'react'
import * as UI from 'one/ui'

function CallTile() {
  const [floating, setFloating] = useState(false)
  return (
    <div>
      <UI.PictureInPicture
        style={{ width: 240, height: 320 }}
        active={floating}
        onActiveChange={setFloating}
      >
        <Participant />
      </UI.PictureInPicture>
      <button type="button" onClick={() => setFloating(!floating)}>{floating ? 'Return' : 'Pop out'}</button>
    </div>
  )
}
```

When the window closes from its own controls, `onActiveChange(false)` resets
`floating`, so the button reads correctly and the next press opens it again.
