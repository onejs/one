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

On macOS, HTML and `one/ui` controls sit beside `one/macos` AppKit controls. `one/desktop` declares windows (`routes/_desktop.ts`), the application menu and docked windows, and `routes/_commands.ts` declares commands with their keyboard shortcuts. See [Native macOS and Linux](guides-desktop-native.md).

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

To keep a browser-based editor or reader in a native screen, bundle its HTML,
scripts and styles together. Give the view a height or let it fill a flex
container. Use a platform file for each host.

| | iOS | Android |
| --- | --- | --- |
| Component | [`iOS.WebView`](native/ios-media.md#webview) from `one/ios` | `Android.WebView` from `one/android` |
| Local document | `html={html}` | `source={{ html }}` |
| Remote page | `url={url}` | `source={{ uri: url }}` |
| Receive a string | `onMessage` | `onMessage` |
| Send to the page | Set `command="postMessage"` and `commandValue`, then increment `commandRevision` | Call `ref.current.evaluateJavaScript(source)` |

The page sends a string with `window.ReactNativeWebView.postMessage(data)`.
On Android the bridge arrives after page load. Put the page's first send in
`injectedJavaScript`, which runs after the bridge is installed. If the page
listens for its own messages too, ignore the port transfer event
(`event.ports.length > 0`). On iOS a `postMessage` command reaches the
page's `window` as a `message` event.

Keep the document source stable when sending new data. Replacing the HTML
reloads the page and discards its selection and scroll position.
