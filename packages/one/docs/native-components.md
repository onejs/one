---
title: "Native components"
description: "Portable one/ui controls and overlays plus platform-specific one/ios, one/macos, and one/android components."
---

Start with HTML, CSS and `one/ui` controls, which run on the web, iOS, macOS, Android and Linux from one codebase. Reach for `one/ios`, `one/macos` or `one/android` when a screen should use a SwiftUI, AppKit or Compose widget directly.

## `one/ui`

Each `one/ui` control has the same props on the web and on native:

| Family | Exports on `one/ui` |
| --- | --- |
| Actions and inputs | `Button`, `CommandButton`, `Input`, `TextArea`, `DateField`, `Checkbox`, `Radio`, `RadioGroup`, `Switch`, `Slider`, `Toggle`, `ToggleGroup`, `Field`, `Fieldset`, `Form`, `Group` |
| Dialogs, sheets, and menus | `Dialog` (`presentation="adaptive"`), `Sheet`, `AlertDialog`, `Popover`, `Menu`, `ContextMenu`, `Select`, `Tooltip`, `Toast` |
| Lists and navigation | `VirtualList`, `Scroll`, `List`, `ListItem`, `Tabs`, `Accordion`, `Collapsible`, `Toolbar`, `Menubar`, `Swipeable`, `Progress`, `Spinner` |
| Content, graphics, motion | `Code`, `Diff`, `Presence`, `Canvas`, `Drawing`, `Shader`, `ShaderEffect`, `MediaViewer`, `Glass`, `Blur`, `EdgeFade`, `Camera` |
| Platform views and helpers | `SafeArea` (`Provider`, `View`, `initialMetrics`), `ReservedRegions`, `Fonts`, `TextInput` |

Markdown is the `Markdown` component from [`one/markdown`](markdown.md). See the references for [Form controls](ui-controls.md), [Dialog](ui-dialog.md), [Sheet](ui-sheet.md), [Menu](ui-menu.md), [Popover, Tooltip, and Toast](ui-popover.md), [VirtualList](ui-virtual-list.md), [Tabs, Presence, and Glass](ui-disclosure.md), and [Code and Diff](ui-code.md).

## iOS: SwiftUI and UIKit

Use `one/ios` in `.ios.tsx` files or behind `process.env.ONE_PLATFORM === 'ios'`.

| Family | Components and reference |
| --- | --- |
| Layout | [HStack, VStack, ZStack, Spacer, LabeledContent, grids, lazy stacks](native/ios-stacks.md) |
| Groups & Glass | [Group, ControlGroup, DisclosureGroup, GroupBox, ViewThatFits, GlassEffectContainer](native/ios-groups.md), `iOS.GlassEffect` |
| Lists & Forms | [List, ScrollView, Form, Section, Overlay, ViewSlot, SwipeActions](native/ios-lists.md) |
| Actions | [Button, Toggle, Slider, Stepper, PasteButton, ShareLink, SignInWithAppleButton](native/ios-buttons-toggles.md) |
| Text & Pickers | [TextField, SecureField, TextEditor](native/ios-text-fields.md), [Picker, DatePicker, ColorPicker](native/ios-pickers.md) |
| Presentation | [Sheet, FullScreenCover, Popover, Alert, ConfirmationDialog](native/ios-presentations.md) |
| Navigation & Chrome | [NavigationStack, Toolbar](native/ios-navigation.md), [TabView, Pager](native/ios-tabs-pager.md), [Zoom transitions](native/zoom-transitions.md); the router's [`Stack.Toolbar`](native/toolbar.md) and [`Split`](native/split-view.md) |
| Media, Charts & Store | [ProgressView, Gauge](native/ios-progress-gauges.md), [Image, VideoPlayer, PhotosPicker, Map, QuickLook](native/ios-media.md), [Swift Charts](native/ios-charts.md), [StoreView, ProductView](native/ios-store.md) |

`style` places the view in One's layout; `swiftStyle` applies SwiftUI modifiers. To animate several SwiftUI controls together, bind them to `useNativeState` values and set those inside `iOS.withAnimation('spring', () => level.set(100))`.

## macOS: AppKit

A Mac app looks native when its chrome and controls are AppKit's own. Use `one/macos` in `.macos.tsx` files or behind `process.env.ONE_PLATFORM === 'macos'`, and keep HTML and CSS for the content between them.

| Part of the app | Use |
| --- | --- |
| Windows, menu bar and shortcuts | `routes/_desktop.ts` (`defineDesktop` from `one/desktop`) and `routes/_commands.ts` (`defineCommands`). See [Desktop apps](guides-desktop-native.md). |
| Sidebar and columns | The router's [`Split`](native/split-view.md), a native split view |
| Window toolbar | The router's [`Stack.Toolbar`](native/toolbar.md) with `placement="left"` or `"right"`, whose items become window toolbar items |
| Buttons | `macOS.Button` (`NSButton`): `title`, `systemImage`, `prominent`, `bezelStyle="glass"` |
| Switches, segments and pop-ups | `macOS.Toggle` (a system switch), `macOS.SegmentedControl` (`NSSegmentedControl`) and `macOS.PopUpButton` (`NSPopUpButton`) |
| SF Symbols | `macOS.Image` with `systemName` |
| Menus, dialogs, sheets and popovers | `Menu`, `ContextMenu`, `Dialog`, `AlertDialog`, `Sheet` and `Popover` from `one/ui`, which present with `NSMenu` and AppKit windows |
| Glass | `UI.Glass` (`NSGlassEffectView`) |
| Any other AppKit view | Create it with the generated SDK in `one/macos/<Framework>` and show it with `macOS.AppKitView` ([Native capabilities](native.md)) |

```tsx fileName=components/ViewOptions.macos.tsx
import { useState } from 'react'
import { macOS } from 'one/macos'

export function ViewOptions() {
  const [mode, setMode] = useState(0)
  const [compact, setCompact] = useState(false)
  return (
    <div style={{ display: 'flex', gap: 12, alignItems: 'center' }}>
      <macOS.SegmentedControl
        labels={['List', 'Grid']}
        selectedIndex={mode}
        onChange={(event) => setMode(event.selectedIndex)}
      />
      <macOS.Toggle label="Compact" isOn={compact} onIsOnChange={(event) => setCompact(event.isOn)} />
      <macOS.Button title="New Note" systemImage="square.and.pencil" prominent />
    </div>
  )
}
```

## Android: Compose

Use `one/android` in `.android.tsx` files or behind `process.env.ONE_PLATFORM === 'android'`.

| Family | Components |
| --- | --- |
| Layout | `Column`, `Row`, `FlowRow`, `Box`, `Spacer`, `LazyColumn`, `LazyRow` |
| Surfaces & Content | `Card`, `ElevatedCard`, `OutlinedCard`, `Surface`, `Text`, `Icon`, `Image`, `Badge`, `ListItem` |
| Actions & Selection | `Button`, `IconButton`, `FloatingActionButton`, `Switch`, `Checkbox`, `RadioButton`, `SegmentedButton`, `FilterChip` |
| Input & Presentation | `TextField`, `Slider`, `DatePicker`, `TimePicker`, `Dialog`, `AlertDialog`, `ModalBottomSheet`, `Snackbar` |

Give the outermost Compose view a `style` with a finite size, and use `composeStyle` on the views inside it. See the [Compose reference](native/android-compose.md), [Android icons](native/android-icons.md), and [Android color](native/android-color.md).

## Web views

`WebView` from `one/ui` shows a page in a native screen. Give it a height or let it fill a flex container.

```tsx
import { useRef } from 'react'
import { WebView, type WebViewHandle } from 'one/ui'

export function Site() {
  return <WebView source="https://example.com" style={{ flex: 1 }} />
}

export function Widget({ html }: { html: string }) {
  const page = useRef<WebViewHandle>(null)
  return (
    <WebView
      ref={page}
      source={{ html, baseUrl: 'https://example.com' }}
      onMessage={(data) => console.log(data)}
      onLoadEnd={() => page.current?.postMessage('ready')}
    />
  )
}
```

`source` is a page's URL, or a document with the origin its relative links resolve against. `script` runs in every page when its document finishes loading. The page sends a string with `window.oneWebView.postMessage(data)`, and `ref.current.postMessage(data)` reaches the page's `window` as a `message` event. The ref also has `goBack()`, `goForward()`, `reload()` and `evaluate(script)`. Events are `onLoadStart`, `onLoadEnd`, `onNavigate`, `onError`, `onHttpError`, `onMessage`, `onProcessTerminate` and `onScroll`.

`onScroll` reports the page's scroll offset in points on iOS and Android, and for an `html` document on the web. `inset` gives the page space to scroll under, such as a translucent header, on iOS. `swipeNavigation` turns on edge swipes for back and forward on iOS and macOS.

On the web, `WebView` renders an `<iframe>`, where `script`, `onMessage` and `evaluate` reach only an `html` document, which shares the app's origin. On macOS, Linux and Windows a link the page opens stays in the view.

Keep the document source stable when sending new data. Replacing the HTML reloads the page and discards its selection and scroll position.

An `<iframe>` with `src` or `srcDoc` works on the web, iOS, Android, macOS, Linux and Windows, and fires `onLoad` when its page loads. Use `WebView` when the app and the page talk to each other.

For SwiftUI's own web view features, use the generated [`iOS.WebView`](native/ios-media.md#webview).

## DOM components

Put `'use dom'` at the top of a file to run its default export in a web view on native, with the full browser DOM: canvas libraries, `contentEditable`, and packages written for React DOM. On the web it renders like any component. It works on iOS, Android, macOS, Linux and Windows.

```tsx fileName=components/Chart.tsx
'use dom'
import { useState, type Ref } from 'react'
import { useDOMImperativeHandle, type DOMProps } from 'one/dom'

export default function Chart({
  points,
  onSelect,
  ref,
}: {
  points: number[]
  onSelect: (index: number) => Promise<void>
  dom?: DOMProps
  ref?: Ref<{ reset(): Promise<void> }>
}) {
  const [selected, setSelected] = useState(-1)
  useDOMImperativeHandle(ref, () => ({ reset: async () => setSelected(-1) }), [])
  return (
    <ul>
      {points.map((point, index) => (
        <li
          key={index}
          style={{ fontWeight: index === selected ? 700 : 400 }}
          onClick={() => {
            setSelected(index)
            void onSelect(index)
          }}
        >
          {point}
        </li>
      ))}
    </ul>
  )
}
```

```tsx fileName=routes/stats.tsx
import { useRef } from 'react'
import Chart from '../components/Chart'

export default function Stats() {
  const chart = useRef<{ reset(): Promise<void> }>(null)
  return (
    <main>
      <Chart
        ref={chart}
        points={[3, 8, 5]}
        onSelect={async (index) => console.log('selected', index)}
        dom={{ matchContents: true }}
      />
      <button onClick={() => chart.current?.reset()}>Reset</button>
    </main>
  )
}
```

The file exports one default component, plus types. Its props cross to the page as JSON values, and a function prop becomes an async action the page calls. `useDOMImperativeHandle` gives the app's ref async methods that run in the page. `dom` holds the native options: `style`, `scrollEnabled`, `matchContents` (size the view to the page's height), `onLoad` and `onError`. The component fills its container's width.

A release build embeds each component's page, scripts and styles in the app, so it loads offline. In development the dev server serves it and rebuilds it on each load. Keep `'use dom'` files out of `routes/`.
