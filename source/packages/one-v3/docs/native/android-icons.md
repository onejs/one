---
title: Android Icons
description: Material Symbols icons for the Android Compose surface
---

<NativeHero
  src="/native/android-icons.webp"
  alt="Android.Icon outlined and filled Material Symbols"
/>

`Android.Icon` draws a Material Symbols icon inside a Compose tree. The
outlined and filled fonts are bundled, so icons render offline and without a
frame of delay.

Use it for any icon inside Compose content. For an icon that also renders on
iOS and web, use [`UI.Icon`](icons.md), which takes a separate icon for
each platform.

## Usage

```tsx
import { Android } from 'one/android'

function NextRow({ next }: { next: () => void }) {
  return (
    <Android.Row spacing={12}>
      <Android.Icon name="star" filled composeStyle={{ foregroundColor: '#FFC107' }} />
      <Android.Button label="Next" icon="arrow_forward" onPress={next} />
    </Android.Row>
  )
}
```

## How it works

The icon looks its name up in the generated glyph table and draws that
codepoint from the bundled font at `size` dp. An unknown name or a size that
is not a positive number throws when the icon renders.
`composeStyle.foregroundColor` tints the glyph. With an `accessibilityLabel`
it is read aloud; without one it is decorative. A Button's `icon` and
`iconFilled` take the same names and follow the button's content color.

<PropsTable
  title="Props"
  source="composeTypes.ts#ComposeIconProps"
  data={[
    {
      "name": "name",
      "required": true,
      "type": "ComposeIconName",
      "description": "A Material Symbols name, such as star or arrow_forward."
    },
    {
      "name": "size",
      "type": "number",
      "default": "24",
      "description": "The size in dp. Must be positive."
    },
    {
      "name": "filled",
      "type": "boolean",
      "default": "false",
      "description": "The filled glyph instead of the outlined one."
    }
  ]}
/>

`name` takes the snake_case names from
[fonts.google.com/icons](https://fonts.google.com/icons). `ComposeIconName`
lists all 4,284, so a typo fails type checking. The icon also takes the
shared node props from [Compose](android-compose.md).

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | Throws | Bundled font | Throws |
| Names | None | 4,284 symbols | None |

## Limits and gotchas

- **Android only.** The icon throws outside an Android build; keep those
  branches behind platform checks.
- **Names are checked twice.** A typo fails type checking, and an unknown
  name that slips through throws at render.
