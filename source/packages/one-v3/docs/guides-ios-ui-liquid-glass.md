---
title: "Liquid Glass"
description: "Layer SwiftUI controls, Liquid Glass surfaces, native toolbars, and sheets onto portable One screens without breaking web or Android."
---

Start every screen with portable HTML, CSS and `UI.*` controls so it runs on the web, iOS, Android, macOS and Linux. When an iOS surface should take Apple's system look, such as Liquid Glass or a SwiftUI `Form`, put those views in `.ios.tsx` files so shared modules stay portable.

## Keep platform boundaries clean

Import the component without its suffix, and put an `.ios.tsx` file beside a portable `.tsx` file:

```text
components/
├── FloatingBar.ios.tsx   # SwiftUI GlassEffectContainer on iOS
└── FloatingBar.tsx       # Portable HTML / one/ui fallback on web, Android, and desktop
```

`iOS.*` views throw on the web and are missing on Android. Keep them in `.ios.tsx` files, or behind `process.env.ONE_PLATFORM === 'ios'`, and `one check` reports any shared file that reaches them.

## Liquid Glass surfaces

On iOS 26 and later, `iOS.GlassEffect` applies Liquid Glass to its SwiftUI children. Put neighbouring floating controls in one `iOS.GlassEffectContainer` so the system merges their glass shapes:

```tsx fileName=components/FloatingBar.ios.tsx
import { iOS } from 'one/ios'

export function FloatingBar({
  onAdd,
  onFilter,
}: {
  onAdd: () => void
  onFilter: () => void
}) {
  return (
    <iOS.GlassEffectContainer spacing={12}>
      <iOS.HStack spacing={8}>
        <iOS.Button label="Add" onPress={onAdd} swiftStyle={{ glassEffect: 'regular' }} />
        <iOS.Button label="Filter" onPress={onFilter} swiftStyle={{ glassEffect: 'regular' }} />
      </iOS.HStack>
    </iOS.GlassEffectContainer>
  )
}
```

For a rounded glass card, pass `shape="roundedRectangle"` with `cornerRadius`:

```tsx fileName=components/NowPlayingCard.ios.tsx
import { iOS } from 'one/ios'

export function NowPlayingCard({ title }: { title: string }) {
  return (
    <iOS.GlassEffect
      glass="regular"
      shape="roundedRectangle"
      cornerRadius={16}
      interactive
    >
      <iOS.Text text={title} />
    </iOS.GlassEffect>
  )
}
```

Choose the glass for each surface:

- `regular`: the default, for chrome over scrolling content, toolbars and action pills.
- `clear`: controls over photos, maps or video, where seeing through matters more than contrast.
- `identity`: no glass, with the subtree kept mounted, for turning the effect off.

`UI.Glass` takes div props, `style` and `skin` on every platform: SwiftUI's regular glass on iOS (the regular material before iOS 26), an `NSGlassEffectView` on macOS, a solid Material 3 `surfaceContainer` on Android, and a backdrop blur on web, Linux and Windows. Its corners follow the style's `borderRadius`. For cross-platform backdrop blur and edge fades (such as headers over scrolling feeds), use `UI.Blur` and `UI.EdgeFade`. See [Effects](native/effects.md) and [iOS Groups](native/ios-groups.md).

## SwiftUI forms and settings screens

Settings screens suit `.ios.tsx` routes. `iOS.Form`, `iOS.Section`, `iOS.Toggle` and `iOS.DisclosureGroup` are SwiftUI's grouped list, with its spacing and Dynamic Type:

```tsx fileName=routes/settings.ios.tsx
import { iOS } from 'one/ios'
import { useState } from 'react'

export default function SettingsScreen() {
  const [alerts, setAlerts] = useState(true)
  const [advancedOpen, setAdvancedOpen] = useState(false)
  const [debugMode, setDebugMode] = useState(false)

  return (
    <iOS.Form style={{ flex: 1 }}>
      <iOS.Section title="General">
        <iOS.Toggle label="Notifications" isOn={alerts} onIsOnChange={setAlerts} />
        <iOS.DisclosureGroup
          label="Advanced"
          isExpanded={advancedOpen}
          onIsExpandedChange={setAdvancedOpen}
        >
          <iOS.Toggle label="Debug overlay" isOn={debugMode} onIsOnChange={setDebugMode} />
        </iOS.DisclosureGroup>
      </iOS.Section>
    </iOS.Form>
  )
}
```

Keep a portable `routes/settings.tsx` beside it, built from `UI.Switch` and HTML, for the web, Android and the desktop.

## Native dialogs, sheets, and context menus

The shared `one/ui` controls already present natively on iOS with no separate file:

| Control | Behavior |
| --- | --- |
| `Dialog.Root` (`presentation="adaptive"`) | Uses a UIKit form sheet at 600 pt and wider and a sheet sized to its content below that on iOS, Material dialogs and detent bottom sheets on Android, and a responsive dialog/sheet on web. |
| `ContextMenu.Trigger` | Attaches a UIKit context menu to your trigger on iOS while keeping its layout and styling. |
| `<Stack.Screen options={{ presentation: 'sheet' }} />` | Presents a native sheet in an iOS stack, and renders through `<Presentations />` on the web. |
| Native SwiftUI routes (`.swift`) | Put a `.swift` file in `routes/` when an entire screen belongs in SwiftUI. See [Native screens](native-screens.md). |

## Check every target

`one check` checks every target by default, so it catches shared code that reaches an iOS-only API:

```bash
one check
```

## Related

- [iOS Groups](native/ios-groups.md)
- [iOS Navigation and Toolbar](native/ios-navigation.md)
- [Tabs, Presence, and Glass](ui-disclosure.md)
- [Dialog](ui-dialog.md)
- [Sheet](ui-sheet.md)
- [Menu](ui-menu.md)
- [Build and run native iOS apps](guides-ios-native.md)
