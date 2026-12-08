---
title: Icons
description: One icon component that draws an SF Symbol on iOS and a Material Symbol on Android, colored by role
---

<NativeHero
  src="/native/icon.webp"
  alt="UI.Icon on iOS and Android: SF Symbols and Material Symbols in each color role"
/>

`UI.Icon` takes an icon element per platform, renders the one for the
current platform, and colors it with that platform's system colors: an SF
Symbol on iOS, a Material Symbol on Android, and any element on web.

Color it by role, such as `secondary` or `danger`, and the icon follows the
system palette in light and dark mode with no React re-render.

The Android side is not wired yet: `UI.Icon` is not available in
Android builds. Render `Android.Icon` directly there until it is.

## Usage

```tsx
import * as UI from 'one/ui'
import { iOS } from 'one/ios'
import { Android } from 'one/android'

const share = {
  ios: <iOS.Image systemName="square.and.arrow.up" accessibilityLabel="Share" />,
  android: <Android.Icon name="share" accessibilityLabel="Share" />,
}

function ShareIcon() {
  return <UI.Icon icons={share} colorRole="accent" />
}
```

Keep the `icons` object at module scope and reuse it. A label makes the icon
readable by VoiceOver and TalkBack; without one it is decoration.

## How it works

The component picks the element for the platform and clones it with color
and size added. It renders nothing of its own.

| Platform | Behavior |
| --- | --- |
| iOS | Requires an `iOS.Image` element, which draws the symbol with SwiftUI's `Image(systemName:)`. The role becomes the image's foreground style, a UIKit dynamic color, so it follows the color scheme inside SwiftUI; `accent` uses SwiftUI's accent color. The size comes from `swiftStyle.fontSize`, 24 points by default, and the same width and height go to both One's layout and SwiftUI, so the icon measures the same in both. |
| Android | Takes an `Android.Icon` element, a Compose `Icon` drawing a Material Symbol, 24 dp by default. The role mapping below is the intended one; `UI.Icon` itself is not in Android builds yet. |
| Web | Returns `icons.web` unchanged, or nothing when it is missing. |

Passing `color` instead of `colorRole` sets the foreground color directly.

## API reference

<PropsTable
  title="UI.Icon"
  source="ui/iconTypes.ts#IconProps"
  data={[
    {
      "name": "icons",
      "required": true,
      "type": "IconElements",
      "description": "The element for each platform."
    },
    {
      "name": "colorRole",
      "type": "IconColorRole",
      "default": "\"primary\"",
      "description": "A system color by role. Not with color."
    },
    {
      "name": "color",
      "type": "ColorValue",
      "description": "A fixed color. Not with colorRole."
    }
  ]}
/>

<PropsTable
  title="IconElements"
  source="ui/iconTypes.ts#IconElements"
  data={[
    {
      "name": "ios",
      "type": "ReactElement<ImageProps>",
      "description": "A iOS.Image element. Anything else throws on iOS."
    },
    {
      "name": "android",
      "type": "ReactElement<ComposeIconProps>",
      "description": "A Android.Icon element."
    },
    {
      "name": "web",
      "type": "ReactElement",
      "description": "Rendered as is on web. Without it, web renders nothing."
    }
  ]}
/>

Each role maps to these colors:

| Role | iOS |
| --- | --- |
| primary | `label` |
| secondary | `secondaryLabel` |
| tertiary | `tertiaryLabel` |
| accent | The app accent color |
| danger | `systemRed` |

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| `UI.Icon` | Yes | Not yet | Yes |
| Element | SwiftUI Image | Compose Icon | Your element |
| Glyphs | SF Symbols | Material Symbols | Your own |
| Default size | 24 points | 24 dp | Your element's |
| Color roles | UIKit system colors | | Not applied |

## Limits and gotchas

- **Both native elements are required.** The type requires `ios` and
  `android`, and iOS throws if its element is not a `iOS.Image`.
- **Size iOS icons with `swiftStyle`.** `swiftStyle.fontSize` sets the symbol
  size and the frame; `swiftStyle.width` and `height`, or numeric
  `style.width` and `height`, override one side.
- **Web is up to you.** No role or size is applied on web; style the element
  you pass.
- **Roles and `color` exclude each other.** The type allows one or the other.
  With `color`, no role is sent.

## Examples

### A danger action in a row

```tsx examples/native/DeleteRow.tsx
import * as UI from 'one/ui'
import { iOS } from 'one/ios'
import { Android } from 'one/android'

const trash = {
  ios: <iOS.Image systemName="trash" swiftStyle={{ fontSize: 18 }} />,
  android: <Android.Icon name="delete" size={18} />,
}

export function DeleteRow({ onDelete }: { onDelete: () => void }) {
  return (
    <button type="button" onClick={onDelete} aria-label="Delete" style={{ flexDirection: 'row', gap: 8 }}>
      <UI.Icon icons={trash} colorRole="danger" />
      <span>Delete</span>
    </button>
  )
}
```

The label is on the button, so the icon stays unlabeled and VoiceOver reads
"Delete" once.

### A brand color on every platform

```tsx examples/native/Liked.tsx
import * as UI from 'one/ui'
import { iOS } from 'one/ios'
import { Android } from 'one/android'

const heart = {
  ios: <iOS.Image systemName="heart.fill" accessibilityLabel="Liked" />,
  android: <Android.Icon name="favorite" accessibilityLabel="Liked" />,
}

export function Liked() {
  return <UI.Icon icons={heart} color="#E5484D" />
}
```

A fixed `color` skips the system palette, so the heart is the same red in
light and dark mode.
