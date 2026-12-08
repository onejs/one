---
title: iOS Color
description: Type-safe UIKit semantic colors under iOS.Color
---

<NativeHero
  src="/native/ios-color.webp"
  alt="iOS.Color system tints and grays as swatches"
/>

`iOS.Color` gives 38 typed UIKit color roles for text, fills,
backgrounds, and separators. They follow light mode, dark mode, and
increased contrast without a React appearance subscription.

## Usage

```tsx fileName=components/Hello.ios.tsx
import { iOS } from 'one/ios'

function Hello() {
  return (
    <div style={{ backgroundColor: iOS.Color.secondarySystemBackground }}>
      <span style={{ color: iOS.Color.label }}>Hello</span>
    </div>
  )
}
```

Both colors resolve natively, so the view tracks appearance changes with no
re-render.

## How it works

Each role is a color keyword that UIKit resolves for the view's appearance.
In React Native compatibility builds (`native.reactNative: true`), the
roles are `PlatformColor` values instead.

## Colors

| Group | Names |
| --- | --- |
| Tints | `systemBlue`, `systemBrown`, `systemCyan`, `systemGreen`, `systemIndigo`, `systemMint`, `systemOrange`, `systemPink`, `systemPurple`, `systemRed`, `systemTeal`, `systemYellow` |
| Grays | `systemGray`, `systemGray2`, `systemGray3`, `systemGray4`, `systemGray5`, `systemGray6` |
| Text | `label`, `secondaryLabel`, `tertiaryLabel`, `quaternaryLabel`, `placeholderText`, `link`, `darkText`, `lightText` |
| Fills | `systemFill`, `secondarySystemFill`, `tertiarySystemFill`, `quaternarySystemFill` |
| Backgrounds | `systemBackground`, `secondarySystemBackground`, `tertiarySystemBackground` |
| Grouped backgrounds | `systemGroupedBackground`, `secondarySystemGroupedBackground`, `tertiarySystemGroupedBackground` |
| Separators | `separator`, `opaqueSeparator` |

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Reads | UIKit color | No `one/ios` | `null` |
| Tracking | System wide | | None |

On web every color reads `null`, and Android builds have no `one/ios` at
all. Pick a color per platform, or use [Android Color](android-color.md)
on Android.

## Limits and gotchas

- **Guard every read with a platform check.** Web reads `null`, which is
  not a fallback color, and Android has no `one/ios` to read from.
- **React Native compatibility builds accept additional string keys.** These
  pass through to `PlatformColor` as written.

## Credit

The iOS color helpers are adapted from
[Expo Router](https://github.com/expo/expo).
