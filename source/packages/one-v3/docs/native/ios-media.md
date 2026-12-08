---
title: iOS Media and Empty States
description: SwiftUI Image, shapes, VideoPlayer, LivePhotoView, WebView, Map, and empty states under one/ios
---

<NativeHero
  src="/native/ios-media.webp"
  alt="one/ios shapes, SF Symbols in several rendering modes, and a ContentUnavailableView"
/>

`one/ios` media, shapes, and empty states are SwiftUI's own: `Image` and
`AsyncImage`, the shape views, `VideoPlayer`, `LivePhotoView`, `WebView`,
`Map` with its MapKit controls, `ContentUnavailableView`, and `EmptyView`.
Shapes fill the box their `style` gives them; players and the web view take
commands with revisions; the map and empty states render their content
natively.

Use these when the system should draw the media: symbols, shapes, video
with transport controls, a Live Photo, embedded web content, or a map. For
bundled, remote, and cross-platform images use [UI.Image](image.md),
and for a cross-platform map with polylines, polygons, and circles use
[UI.Map](map.md). These views are iOS only.

## Usage

```tsx
import { iOS } from 'one/ios'

function Status() {
  return (
    <iOS.VStack spacing={8}>
      <iOS.Image systemName="wifi" swiftStyle={{ imageScale: 'large' }} />
      <iOS.RoundedRectangle fill="blue" cornerRadius={12} style={{ height: 64 }} />
    </iOS.VStack>
  )
}
```

The symbol draws at large scale, and the shape fills the available width
at a fixed height.

Every view also accepts `accessibilityLabel`, `accessibilityHint`,
`accessibilityValue`, `testID`, `style`, `onLayout`, and `swiftStyle`.

## How it works

Media views host their SwiftUI content like any `one/ios` control. Symbols and shapes measure from SwiftUI; players, the web view,
and the map fill the box they are given, so give them an explicit size or
flex. Commands run through a command string plus a revision: set the command
and increment the revision for each run, including repeats, and native
acknowledges each revision once.

Video keeps its position when other props change and creates a new player only
when `url` changes. The Live Photo loader reads local Photos data and does
not download an iCloud original. Web content loads once per `url` or `html`
value, while the bridge script and navigation policy are configuration set at
creation.

## Image

`Image` draws an SF Symbol by name, or a remote image from `uri`.

```tsx
import { iOS } from 'one/ios'

function Weather() {
  return (
    <>
      <iOS.Image
        systemName="cloud.sun.rain.fill"
        swiftStyle={{ symbolRenderingMode: 'multicolor', imageScale: 'large' }}
      />
      <iOS.Image systemName="wifi" variableValue={0.5} />
    </>
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#ImageProps"
  data={[
    {
      "name": "systemName",
      "type": "SFSymbolName | \"\"",
      "default": "\"\"",
      "description": "The SF Symbol to draw."
    },
    {
      "name": "uri",
      "type": "string",
      "default": "\"\"",
      "description": "A remote image to draw in place of a symbol. It fills its frame."
    },
    {
      "name": "renderingMode",
      "type": "\"original\" | \"template\"",
      "default": "\"original\"",
      "description": "template lets a toolbar tint a remote image."
    },
    {
      "name": "variableValue",
      "type": "number",
      "description": "From 0 to 1, for symbols that fill in steps."
    },
    {
      "name": "resizable",
      "type": "boolean",
      "default": "false",
      "description": "Scales a symbol to its frame instead of its point size."
    }
  ]}
/>

`symbolRenderingMode`, `symbolVariant`, and `imageScale` are SwiftUI modifiers
set through `swiftStyle`. Size a symbol with
`swiftStyle={{ fontSize }}` and give the view a matching `width` and
`height`, or the layout gives it less room than the glyph and neighbors
overlap it.

## AsyncImage

`AsyncImage` is SwiftUI's `AsyncImage`. It shows a placeholder while it loads
the image at `url`, then draws the image at its own size. Pass `url=""` to
use the SDK nil URL and keep its default placeholder.

```tsx
import { iOS } from 'one/ios'

function Logo() {
  return <iOS.AsyncImage url="https://reactnative.dev/img/tiny_logo.png" scale={2} />
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#AsyncImageProps"
  data={[
    {
      "name": "url",
      "required": true,
      "type": "string",
      "description": "The image URL. \"\" shows only the placeholder."
    },
    {
      "name": "scale",
      "type": "number",
      "default": "1",
      "description": "Image pixels per point."
    }
  ]}
/>

On iOS 27, changing only `scale` or setting `url` to nil retains the loaded
image under its current identity, matching SwiftUI. Change the React `key` to
recreate the image with a new scale or show the nil URL placeholder.

This binding exposes `init(url:scale:)`. The SDK's image-content, placeholder,
and phase builders, and the iOS 27 request initializers, are not bound: their
callbacks return generic SwiftUI view values or take `URLRequest`, which the
generated constructor bridge cannot carry.

## Shapes

`Circle`, `Capsule`, `Rectangle`, and `Ellipse` fill a SwiftUI shape with
`fill`, a color value, plus an optional `strokeBorder` drawn inside the edge
over the fill, `lineWidth` points wide. A shape fills the box its `style`
gives it; widths must be zero or more.

```tsx
import { iOS } from 'one/ios'

function Badges() {
  return (
    <>
      <iOS.Circle fill="red" style={{ width: 32, height: 32 }} />
      <iOS.Capsule fill="white" strokeBorder="gray" lineWidth={2} style={{ width: 64, height: 32 }} />
    </>
  )
}
```

<PropsTable
  title="Circle, Capsule, Rectangle, Ellipse"
  source="generated/controlTypes.ts#RectangleProps"
  data={[
    {
      "name": "fill",
      "type": "ColorValue",
      "description": "The fill color. Every shape takes it."
    },
    {
      "name": "strokeBorder",
      "type": "ColorValue",
      "description": "A border color drawn inside the edge."
    },
    {
      "name": "lineWidth",
      "type": "number",
      "default": "1",
      "description": "The border width in points."
    }
  ]}
/>

<PropsTable
  title="RoundedRectangle"
  source="generated/controlTypes.ts#RoundedRectangleProps"
  data={[
    {
      "name": "fill",
      "type": "ColorValue",
      "description": "The fill color. Every shape takes it."
    },
    {
      "name": "strokeBorder",
      "type": "ColorValue",
      "description": "A border color drawn inside the edge."
    },
    {
      "name": "lineWidth",
      "type": "number",
      "default": "1",
      "description": "The border width in points."
    },
    {
      "name": "cornerRadius",
      "type": "number",
      "default": "0",
      "description": "The corner radius in points."
    }
  ]}
/>

<PropsTable
  title="UnevenRoundedRectangle"
  source="generated/controlTypes.ts#UnevenRoundedRectangleProps"
  data={[
    {
      "name": "fill",
      "type": "ColorValue",
      "description": "The fill color."
    },
    {
      "name": "strokeBorder",
      "type": "ColorValue",
      "description": "A border color drawn inside the edge."
    },
    {
      "name": "lineWidth",
      "type": "number",
      "default": "1",
      "description": "The border width in points."
    },
    {
      "name": "topLeadingRadius",
      "type": "number",
      "default": "0",
      "description": "The top leading corner."
    },
    {
      "name": "bottomLeadingRadius",
      "type": "number",
      "default": "0",
      "description": "The bottom leading corner."
    },
    {
      "name": "bottomTrailingRadius",
      "type": "number",
      "default": "0",
      "description": "The bottom trailing corner."
    },
    {
      "name": "topTrailingRadius",
      "type": "number",
      "default": "0",
      "description": "The top trailing corner."
    }
  ]}
/>

`ConcentricRectangle` needs iOS 26 and takes its corners from the enclosing
container shape; with none, its corners can be square. It takes no border.

```tsx
import { iOS } from 'one/ios'

function Panels() {
  return (
    <>
      <iOS.Ellipse fill="blue" style={{ width: 64, height: 32 }} />
      <iOS.RoundedRectangle fill="blue" cornerRadius={12} style={{ width: 120, height: 64 }} />
      <iOS.UnevenRoundedRectangle fill="green" topLeadingRadius={16} bottomTrailingRadius={16} style={{ width: 120, height: 64 }} />
      <iOS.ConcentricRectangle fill="orange" style={{ width: 120, height: 80 }} />
    </>
  )
}
```

<PropsTable
  title="ConcentricRectangle"
  source="generated/controlTypes.ts#ConcentricRectangleProps"
  data={[
    {
      "name": "fill",
      "type": "ColorValue",
      "description": "The fill color."
    }
  ]}
/>

## VideoPlayer

`VideoPlayer` plays a local `file://` or remote video from `url` with AVKit's
native transport controls. `autoplay` starts playback when a URL loads. The
player keeps its position when other props change and creates a new player
only when `url` changes.

```tsx
import { iOS } from 'one/ios'

function Trailer() {
  return <iOS.VideoPlayer url="https://example.com/trailer.mp4" autoplay style={{ height: 220 }} />
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#VideoPlayerProps"
  data={[
    {
      "name": "url",
      "type": "string",
      "default": "\"\"",
      "description": "A file:// or remote video. A new url makes a new player."
    },
    {
      "name": "autoplay",
      "type": "boolean",
      "default": "false",
      "description": "Plays once the video loads."
    },
    {
      "name": "contentFit",
      "type": "\"native\" | \"contain\" | \"cover\"",
      "default": "\"native\"",
      "description": "native is SwiftUI's VideoPlayer; contain and cover use AVPlayerViewController, letterboxed or filled."
    },
    {
      "name": "command",
      "type": "\"play\" | \"pause\" | \"seek\" | \"\"",
      "default": "\"\"",
      "description": "A command to run. See below."
    },
    {
      "name": "commandRevision",
      "type": "number",
      "default": "0",
      "description": "Increase to run command again."
    },
    {
      "name": "seekToMs",
      "type": "number",
      "default": "0",
      "description": "Where a seek goes, in milliseconds."
    },
    {
      "name": "onPlaybackStatus",
      "type": "(state: string, positionMs: number, durationMs: number) => void",
      "description": "loading, playing, paused, ended, or failed, with the time."
    },
    {
      "name": "onVideoReady",
      "type": "(width: number, height: number) => void",
      "description": "The video loaded, with its size."
    },
    {
      "name": "onVideoError",
      "type": "(message: string) => void",
      "description": "The video failed to load or play."
    },
    {
      "name": "onFirstFrame",
      "type": "() => void",
      "description": "The first frame is on screen. Fires only with contain or cover."
    }
  ]}
/>

Set `command` to `play`, `pause`, or `seek` and increment `commandRevision`
for each command, including repeated commands of the same kind. Anything else
throws, as does a command with a zero revision or a revision with no command.
For `seek`, pass a nonnegative `seekToMs`.
`onPlaybackStatus(state, positionMs, durationMs)` reports `loading`,
`playing`, `paused`, `ended`, or `failed` with the current time and duration
in milliseconds; unknown or indefinite duration reports as 0. Status arrives
on state changes, after commands, and about twice per second while playing.
Native transport taps also change the reported status.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function ControlledVideo() {
  const [control, setControl] = useState({ command: '' as '' | 'play' | 'pause' | 'seek', revision: 0, seekToMs: 0 })
  const send = (command: 'play' | 'pause' | 'seek', seekToMs = 0) =>
    setControl((previous) => ({ command, seekToMs, revision: previous.revision + 1 }))

  return (
    <div>
      <iOS.VideoPlayer
        url="https://example.com/trailer.mp4"
        style={{ height: 220 }}
        command={control.command}
        commandRevision={control.revision}
        seekToMs={control.seekToMs}
        onPlaybackStatus={(state, positionMs, durationMs) => console.log(state, positionMs, durationMs)}
      />
      <button type="button" onClick={() => send('play')}>Play</button>
      <button type="button" onClick={() => send('pause')}>Pause</button>
      <button type="button" onClick={() => send('seek', 10_000)}>Skip to 10s</button>
    </div>
  )
}
```

The player follows the app's audio session. This view does not publish Now
Playing metadata or remote transport callbacks. `One.Audio` manages a
separate player with its own remote commands.

## LivePhotoView

`LivePhotoView` displays and plays a Live Photo already in the Photos
library. Request read access with `One.PhotoLibrary.requestReadPermission()`,
then pass the `identifier` of an asset whose `isLivePhoto` is `true`. Give
the view an explicit size. It loads a nondegraded `PHLivePhoto` and shows its
key photo at `ready`. It does not capture or assemble a still and video pair.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function LivePhoto({ assetIdentifier }: { assetIdentifier: string }) {
  const [control, setControl] = useState({ command: '' as '' | 'play' | 'stop', revision: 0 })
  const send = (command: 'play' | 'stop') =>
    setControl((previous) => ({ command, revision: previous.revision + 1 }))

  return (
    <div>
      <iOS.LivePhotoView
        assetIdentifier={assetIdentifier}
        style={{ width: 320, height: 240 }}
        command={control.command}
        commandRevision={control.revision}
        onPlaybackState={(state, errorCode) => console.log(state, errorCode)}
      />
      <button type="button" onClick={() => send('play')}>Play</button>
      <button type="button" onClick={() => send('stop')}>Stop</button>
    </div>
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#LivePhotoViewProps"
  data={[
    {
      "name": "assetIdentifier",
      "required": true,
      "type": "string",
      "description": "The Photos local identifier of a Live Photo."
    },
    {
      "name": "autoplay",
      "type": "boolean",
      "default": "false",
      "description": "Plays once the Live Photo is ready."
    },
    {
      "name": "command",
      "type": "\"play\" | \"stop\" | \"\"",
      "default": "\"\"",
      "description": "A command to run."
    },
    {
      "name": "commandRevision",
      "type": "number",
      "default": "0",
      "description": "Increase to run command again."
    },
    {
      "name": "onPlaybackState",
      "type": "(state: string, errorCode: string) => void",
      "description": "loading, ready, playing, ended, or failed."
    }
  ]}
/>

`autoplay` starts when the nondegraded Live Photo reaches `ready`. Otherwise,
send `play` or `stop` with an increasing positive `commandRevision`, including
for repeated commands. The event order for a normal full play is `loading`,
`ready`, `playing`, `ended`. `stop` returns to `ready` and shows the key
photo. `onPlaybackState` receives `(state, errorCode)`; `errorCode` is `''`
unless `state` is `failed`.

Failures report `E_LIVE_PHOTO_INPUT` for a blank identifier,
`E_LIVE_PHOTO_PERMISSION` without Photos read access,
`E_LIVE_PHOTO_NOT_FOUND` for an unknown or inaccessible asset,
`E_LIVE_PHOTO_NOT_LIVE` for an ordinary image, or `E_LIVE_PHOTO_LOAD` when
Photos cannot supply the Live Photo. The JavaScript wrapper rejects a blank
identifier before mounting. The loader uses local Photos data and does not
download an iCloud original, so a cloud-only asset may fail with
`E_LIVE_PHOTO_LOAD`.

## WebView

`WebView` embeds web content from `url` or an `html` string, exactly one of
the two. Give the view an explicit height, because it fills the box it
is given.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function Help({ url }: { url: string }) {
  const [revision, setRevision] = useState(0)

  return (
    <>
      <iOS.Button label="Reload" onPress={() => setRevision((r) => r + 1)} />
      <iOS.WebView
        url={url}
        command={revision > 0 ? 'reload' : ''}
        commandRevision={revision}
        style={{ height: 400 }}
      />
    </>
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#WebViewProps"
  data={[
    {
      "name": "url",
      "type": "string",
      "default": "\"\"",
      "description": "The page to load."
    },
    {
      "name": "html",
      "type": "string",
      "default": "\"\"",
      "description": "Markup to load in place of a url."
    },
    {
      "name": "script",
      "type": "string",
      "default": "\"\"",
      "description": "JavaScript to insert at document start."
    },
    {
      "name": "command",
      "type": "\"reload\" | \"goBack\" | \"goForward\" | \"evaluate\" | \"postMessage\" | \"\"",
      "default": "\"\"",
      "description": "A command to run. See below."
    },
    {
      "name": "commandRevision",
      "type": "number",
      "default": "0",
      "description": "Increase to run command again."
    },
    {
      "name": "commandValue",
      "type": "string",
      "default": "\"\"",
      "description": "The script or message for evaluate and postMessage."
    },
    {
      "name": "limitsNavigationsToAppBoundDomains",
      "type": "boolean",
      "default": "false",
      "description": "Only allow app-bound domains."
    },
    {
      "name": "inlineMedia",
      "type": "boolean",
      "default": "false",
      "description": "Play page media inline."
    },
    {
      "name": "inspectable",
      "type": "boolean",
      "default": "false",
      "description": "Expose the page to Safari devtools."
    },
    {
      "name": "bounces",
      "type": "boolean",
      "default": "true",
      "description": "Rubber-band past the content edge."
    },
    {
      "name": "onNavigate",
      "type": "(url: string) => void",
      "description": "The page URL changed."
    },
    {
      "name": "onTitleChange",
      "type": "(title: string) => void",
      "description": "The page title changed."
    },
    {
      "name": "onLoadingChange",
      "type": "(loading: boolean, progress: number) => void",
      "description": "Loading started, progressed, or ended."
    },
    {
      "name": "onLoadStart",
      "type": "() => void",
      "description": "A navigation started."
    },
    {
      "name": "onLoadEnd",
      "type": "() => void",
      "description": "A navigation finished."
    },
    {
      "name": "onError",
      "type": "(message: string) => void",
      "description": "A load failed."
    },
    {
      "name": "onHttpError",
      "type": "(statusCode: number) => void",
      "description": "A response carried an HTTP error status."
    },
    {
      "name": "onMessage",
      "type": "(data: string) => void",
      "description": "The page posted a bridge message."
    },
    {
      "name": "onHistoryChange",
      "type": "(canGoBack: boolean, canGoForward: boolean) => void",
      "description": "Back-forward availability changed."
    },
    {
      "name": "onProcessTerminate",
      "type": "() => void",
      "description": "The web content process ended."
    },
    {
      "name": "backForwardNavigationGestures",
      "type": "BackForwardNavigationGesturesBehavior | \"\"",
      "default": "\"\"",
      "description": "Edge swipes to go back and forward."
    },
    {
      "name": "magnificationGestures",
      "type": "MagnificationGesturesBehavior | \"\"",
      "default": "\"\"",
      "description": "Pinch to zoom."
    },
    {
      "name": "linkPreviews",
      "type": "LinkPreviewBehavior | \"\"",
      "default": "\"\"",
      "description": "Long press link previews."
    },
    {
      "name": "elementFullscreen",
      "type": "ElementFullscreenBehavior | \"\"",
      "default": "\"\"",
      "description": "Lets page video go full screen."
    },
    {
      "name": "contentBackground",
      "type": "Visibility | \"\"",
      "default": "\"\"",
      "description": "The web view background."
    }
  ]}
/>

The gesture and behavior props take `automatic`, `enabled`, or `disabled`,
and `""` leaves them unset. Use `html` for markup already in the app:
updating that string loads the new document and reports its title through
`onTitleChange`.

Set `command` to `reload`, `goBack`, `goForward`, `evaluate`, or `postMessage`
and increment `commandRevision` for each command, including repeated commands
of the same kind. A command with a zero revision, or a revision with no
command, throws; `evaluate` and `postMessage` need a `commandValue`.
`evaluate` runs `commandValue` as JavaScript; `postMessage` dispatches a
`message` event whose `data` is `commandValue`. The page calls
`window.ReactNativeWebView.postMessage` to reach `onMessage`. `script` runs at
document start but rebuilds the page when it changes, so it is for fixed page
setup rather than repeated calls.

## PhotosPicker

`iOS.PhotosPicker` is documented with the other pickers in
[iOS Pickers](ios-pickers.md#photospicker).

## Map

`Map` is the SwiftUI map. Latitude must sit between -90 and 90, longitude
between -180 and 180, and distance above zero, or the map throws.

```tsx
import { iOS } from 'one/ios'

function Office({ pins }: { pins: { id: string; label: string; latitude: number; longitude: number }[] }) {
  return (
    <iOS.Map
      latitude={37.7749}
      longitude={-122.4194}
      distance={2000}
      markers={pins}
      onRegionChange={(latitude, longitude, distance) => console.log(latitude, longitude, distance)}
      style={{ flex: 1 }}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#MapProps"
  data={[
    {
      "name": "latitude",
      "type": "number",
      "default": "37.7749",
      "description": "The region center."
    },
    {
      "name": "longitude",
      "type": "number",
      "default": "-122.4194",
      "description": "The region center."
    },
    {
      "name": "distance",
      "type": "number",
      "default": "5000",
      "description": "How far the camera sits from the center, in meters."
    },
    {
      "name": "markers",
      "required": true,
      "type": "readonly MapMarker[]",
      "description": "Pins, each { id, label, latitude, longitude }."
    },
    {
      "name": "onRegionChange",
      "type": "(latitude: number, longitude: number, distance: number) => void",
      "description": "The region when a move ends."
    }
  ]}
/>

### Map controls

`iOS.MapCompass`, `iOS.MapPitchToggle`, and
`iOS.MapUserLocationButton` are the MapKit controls. Nest them under
`Map` and they render in the map's own controls, operating on the owning map.
Any other child throws instead of mounting.

```tsx
import { iOS } from 'one/ios'

function MapWithControls({ pins }: { pins: { id: string; label: string; latitude: number; longitude: number }[] }) {
  return (
    <iOS.Map markers={pins} style={{ flex: 1 }}>
      <iOS.MapCompass />
      <iOS.MapPitchToggle />
    </iOS.Map>
  )
}
```

<PropsTable
  title="Map children"
  source="mapControls.ts#MapControlsSlot"
  data={[
    {
      "name": "children",
      "type": "ReactNode",
      "description": "Map controls: MapCompass, MapPitchToggle, MapUserLocationButton."
    }
  ]}
/>

## ContentUnavailableView

`ContentUnavailableView` renders an empty state with action buttons. Give it a
height or `flex: 1`; it fills the box it is given. A React state
update after an action can change the view or replace it.

```tsx
import { iOS } from 'one/ios'

function NoResults({ reload }: { reload: () => void }) {
  return (
    <iOS.ContentUnavailableView
      title="No results"
      systemImage="magnifyingglass"
      description="Try a different search."
      actions={[{ id: 'retry', label: 'Retry' }]}
      onAction={(id) => {
        if (id === 'retry') reload()
      }}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#ContentUnavailableViewProps"
  data={[
    {
      "name": "title",
      "type": "string",
      "default": "\"\"",
      "description": "The headline."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | \"\"",
      "default": "\"\"",
      "description": "An SF Symbol above the title."
    },
    {
      "name": "description",
      "type": "string",
      "default": "\"\"",
      "description": "Text under the title."
    },
    {
      "name": "actions",
      "required": true,
      "type": "readonly DialogAction[]",
      "description": "Buttons, each { id, label, role }."
    },
    {
      "name": "onAction",
      "type": "(id: string) => void",
      "description": "A tapped action."
    }
  ]}
/>

## EmptyView

`EmptyView` renders nothing. It is a placeholder where SwiftUI expects a view,
with no props beyond the shared view props. Inside a SwiftUI `HStack`, it adds
no visible element or extra spacing. It has zero visible height. In a React
Native container with `gap`, the gaps on either side still apply to its
position in the child list.

```tsx
import { iOS } from 'one/ios'

function MaybeBadge({ count }: { count: number }) {
  return (
    <iOS.HStack>
      <iOS.Text text="Inbox" />
      {count > 0 ? <iOS.Text text={`${count}`} /> : <iOS.EmptyView />}
    </iOS.HStack>
  )
}
```

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | SwiftUI media | Throws | Throws |
| Video | AVKit player | None | None |
| Web | WKWebView | None | None |
| Map | SwiftUI map | None | None |

## Limits and gotchas

- **Commands need revisions.** A command with a zero revision, or a revision
  with no command, throws. Increment the revision for every run, including
  repeats.
- **WebView takes one source.** Exactly one of `url` and `html`; both or
  neither throws.
- **Map bounds are checked.** Latitude, longitude, and a positive distance are
  validated at render, and only the three MapKit controls may nest under a
  map.
- **New shapes gate on iOS.** `ConcentricRectangle` needs iOS 26; other
  shapes render on any supported version.
