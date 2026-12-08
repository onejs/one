---
title: Android Color
description: Material 3 colors through Android.Color
---

<NativeHero
  src="/native/android-color.webp"
  alt="Android.Color dynamic Material 3 roles as swatches"
/>

`Android.Color` reads Material 3 color roles from the system as `#rrggbb`
strings: `material` from the baseline palette, `dynamic` from the wallpaper
colors.

Use it wherever a style takes a color that should track the Material palette.
A role reads the light or dark value for the appearance at the moment you read
it, so re-render on `useSystemScheme()` (or use CSS `light-dark()` for shared
colors) to follow scheme changes. For icons that follow the scheme without a
render, use the `colorRole` prop on [`UI.Icon`](icons.md).

## Usage

```tsx fileName=components/Hello.android.tsx
import { Android } from 'one/android'

function Hello() {
  return (
    <div style={{ backgroundColor: Android.Color.dynamic.surfaceContainer }}>
      <span style={{ color: Android.Color.dynamic.onSurface }}>Hello</span>
    </div>
  )
}
```

## How it works

Each read resolves the role synchronously in native code against the Material 3
theme for the current appearance, and returns the hex string, or null for an
unknown role. Every role is null on iOS and web.

| Key | Value |
| --- | --- |
| `material.<role>` | The baseline Material 3 palette. |
| `dynamic.<role>` | The same role from the wallpaper colors. Before Android 12, which has no wallpaper colors, it is the baseline role. |

`material` and `dynamic` take the same roles:

| Group | Roles |
| --- | --- |
| Primary | `primary`, `onPrimary`, `primaryContainer`, `onPrimaryContainer`, `primaryInverse`, `primaryFixed`, `primaryFixedDim`, `onPrimaryFixed`, `onPrimaryFixedVariant` |
| Secondary | `secondary`, `onSecondary`, `secondaryContainer`, `onSecondaryContainer`, `secondaryFixed`, `secondaryFixedDim`, `onSecondaryFixed`, `onSecondaryFixedVariant` |
| Tertiary | `tertiary`, `onTertiary`, `tertiaryContainer`, `onTertiaryContainer`, `tertiaryFixed`, `tertiaryFixedDim`, `onTertiaryFixed`, `onTertiaryFixedVariant` |
| Error | `error`, `onError`, `errorContainer`, `onErrorContainer` |
| Outline | `outline`, `outlineVariant` |
| Surface | `background`, `onBackground`, `surface`, `onSurface`, `surfaceVariant`, `onSurfaceVariant`, `surfaceInverse`, `onSurfaceInverse`, `surfaceBright`, `surfaceDim`, `surfaceContainer`, `surfaceContainerLow`, `surfaceContainerLowest`, `surfaceContainerHigh`, `surfaceContainerHighest` |

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Reads | Null | Hex string | Null |
| Scheme | None | At read time | None |

## Limits and gotchas

- **Off Android every role is null.** Guard with a platform check or a
  per-platform color; a null color is not a fallback.
- **Reads are snapshots.** A role resolves when read, so re-read when the
  scheme changes instead of caching a value.
- **Unknown roles give null.** Only the listed roles resolve.

## Credit

The Android color types are adapted from
[Expo Router](https://github.com/expo/expo).
