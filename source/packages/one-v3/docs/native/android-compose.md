---
title: Android Compose
description: Jetpack Compose views under one/android
---

<NativeHero
  src="/native/android-compose.webp"
  alt="one/android Compose card with a switch, slider, chips, buttons, and a progress indicator"
/>

Jetpack Compose views under `one/android`, drawn by Material 3. Containers
such as `Column`, `Row`, `Box`, cards, chips, and icon buttons take Compose
children; leaves such as `Text`, `Icon`, `Button`, `Switch`, `TextField`, and
`Slider` take none. Every control is controlled: a value, a change callback,
and a `revision` for resets from outside.

Use them when a screen is Android only and should look and behave like the
system. Every view throws outside an Android build, web included, so keep
them in an Android branch or an `.android.tsx` file.

## Usage

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

export function Settings() {
  const [on, setOn] = useState(true)

  return (
    <Android.Card composeStyle={{ padding: 16 }}>
      <Android.Switch label="Airplane mode" isOn={on} onIsOnChange={setOn} />
    </Android.Card>
  )
}
```

## How it works

Each `one/android` view renders a native node carrying a Compose node type,
and nested nodes form one Compose tree on the Android side. Inside a tree a
node styles through `composeStyle`, which maps to Compose modifiers; `style`
applies only to the root and throws on a nested node. A leaf throws when
given children. A root with no height, flex, or `composeStyle` height
measures its content natively and resizes to fit.

Controls keep their value in a native model with an event count and a
revision, like the iOS controls: a native edit reports up, JavaScript
acknowledges it, and raising `revision` with a new value resets the control
from outside. `TextField` also binds a `NativeState` handle, so keystrokes
reach it without a React render.

## Shared props

Every node takes these. Nodes also take `accessibilityLabel`,
`accessibilityState`, `accessibilityValue`, and `testID`.

<PropsTable
  title="Props"
  source="composeTypes.ts#ComposeNodeProps"
  data={[
    {
      "name": "children",
      "type": "ReactNode",
      "description": "Compose children, on layout nodes."
    },
    {
      "name": "accessibilityRole",
      "type": "ComposeAccessibilityRole",
      "description": "button, switch, checkbox, radio, header, text, adjustable, alert, or progressbar."
    },
    {
      "name": "style",
      "type": "StyleProp<ViewStyle>",
      "description": "React Native style, at the root of a Compose tree only."
    },
    {
      "name": "composeStyle",
      "type": "ComposeStyle",
      "description": "Compose modifiers. See below."
    }
  ]}
/>

<PropsTable
  title="ComposeStyle"
  source="composeTypes.ts#ComposeStyle"
  data={[
    {
      "name": "backgroundColor",
      "type": "ColorValue",
      "description": "The fill behind the node."
    },
    {
      "name": "foregroundColor",
      "type": "ColorValue",
      "description": "The content color, such as an icon tint."
    },
    {
      "name": "padding",
      "type": "number",
      "description": "Padding on every side, in dp."
    },
    {
      "name": "paddingTop",
      "type": "number",
      "description": "Top padding, in dp."
    },
    {
      "name": "paddingRight",
      "type": "number",
      "description": "Right padding, in dp."
    },
    {
      "name": "paddingBottom",
      "type": "number",
      "description": "Bottom padding, in dp."
    },
    {
      "name": "paddingLeft",
      "type": "number",
      "description": "Left padding, in dp."
    },
    {
      "name": "width",
      "type": "number",
      "description": "A fixed width, in dp."
    },
    {
      "name": "height",
      "type": "number",
      "description": "A fixed height, in dp."
    },
    {
      "name": "fillMaxWidth",
      "type": "boolean",
      "description": "Fills the parent width."
    },
    {
      "name": "fillMaxHeight",
      "type": "boolean",
      "description": "Fills the parent height."
    },
    {
      "name": "weight",
      "type": "number",
      "description": "A share of the free space in a Row or Column."
    },
    {
      "name": "cornerRadius",
      "type": "number",
      "description": "Rounds the node, in dp."
    },
    {
      "name": "opacity",
      "type": "number",
      "description": "From 0 to 1."
    },
    {
      "name": "borderColor",
      "type": "ColorValue",
      "description": "The border color."
    },
    {
      "name": "borderWidth",
      "type": "number",
      "description": "The border width, in dp."
    }
  ]}
/>

## Column, Row, Box

`Column` stacks children vertically, `Row` horizontally, and `Box` layers
them. `FlowRow` wraps children across rows. `Spacer` is a gap: with
`composeStyle={{ weight: 1 }}` it takes the free space in a `Row` or
`Column`; with `width` or `height` it is fixed. Any other direct child
takes a positive `weight` the same way.

```tsx
import { Android } from 'one/android'

function Header() {
  return (
    <Android.Row verticalAlignment="centerVertically" spacing={8}>
      <Android.Text text="Title" />
      <Android.Spacer composeStyle={{ weight: 1 }} />
      <Android.Text text="End" />
    </Android.Row>
  )
}
```

<PropsTable
  title="Column"
  source="composeTypes.ts#ComposeColumnProps"
  data={[
    {
      "name": "horizontalAlignment",
      "type": "ComposeHorizontalAlignment",
      "default": "\"start\"",
      "description": "start, centerHorizontally, or end."
    },
    {
      "name": "verticalArrangement",
      "type": "ComposeVerticalArrangement",
      "default": "\"top\"",
      "description": "top, center, bottom, spaceBetween, spaceAround, or spaceEvenly."
    },
    {
      "name": "spacing",
      "type": "number",
      "description": "The gap between children, in dp."
    }
  ]}
/>

<PropsTable
  title="Row"
  source="composeTypes.ts#ComposeRowProps"
  data={[
    {
      "name": "verticalAlignment",
      "type": "ComposeVerticalAlignment",
      "default": "\"top\"",
      "description": "top, centerVertically, or bottom."
    },
    {
      "name": "horizontalArrangement",
      "type": "ComposeHorizontalArrangement",
      "default": "\"start\"",
      "description": "start, center, end, spaceBetween, spaceAround, or spaceEvenly."
    },
    {
      "name": "spacing",
      "type": "number",
      "description": "The gap between children, in dp."
    }
  ]}
/>

<PropsTable
  title="Box"
  source="composeTypes.ts#ComposeBoxProps"
  data={[
    {
      "name": "contentAlignment",
      "type": "ComposeContentAlignment",
      "default": "\"topStart\"",
      "description": "Where children sit: topStart through bottomEnd, or top, bottom, start, end."
    }
  ]}
/>

<PropsTable
  title="FlowRow"
  source="composeTypes.ts#ComposeFlowRowProps"
  data={[
    {
      "name": "horizontalArrangement",
      "type": "ComposeHorizontalArrangement | Readonly<{ spacedBy: number }>",
      "default": "\"start\"",
      "description": "A Row arrangement, or a fixed gap in dp."
    },
    {
      "name": "verticalArrangement",
      "type": "ComposeVerticalArrangement | Readonly<{ spacedBy: number }>",
      "default": "\"top\"",
      "description": "A Column arrangement, or a fixed gap between rows in dp."
    }
  ]}
/>

## Text

```tsx
import { Android } from 'one/android'

function Headline() {
  return <Android.Text text="Hello" fontSize={20} fontWeight="bold" maxLines={1} />
}
```

<PropsTable
  title="Props"
  source="composeTypes.ts#ComposeTextProps"
  data={[
    {
      "name": "text",
      "required": true,
      "type": "string",
      "description": "The text."
    },
    {
      "name": "fontSize",
      "type": "number",
      "description": "The size in sp. The theme body size when unset."
    },
    {
      "name": "fontWeight",
      "type": "ComposeFontWeight",
      "description": "thin, extraLight, light, normal, medium, semiBold, bold, extraBold, or black."
    },
    {
      "name": "textAlign",
      "type": "ComposeTextAlign",
      "description": "unspecified, left, right, center, justify, start, or end."
    },
    {
      "name": "maxLines",
      "type": "number",
      "description": "The most lines shown."
    }
  ]}
/>

## Icon

`Icon` draws a Material Symbol. See [Android Icons](android-icons.md).
For an icon on every platform, use [UI.Icon](icons.md).

```tsx
import { Android } from 'one/android'

function HomeIcon() {
  return <Android.Icon name="home" size={24} />
}
```

<PropsTable
  title="Props"
  source="composeTypes.ts#ComposeIconProps"
  data={[
    {
      "name": "name",
      "required": true,
      "type": "ComposeIconName",
      "description": "The Material Symbol name."
    },
    {
      "name": "size",
      "type": "number",
      "default": "24",
      "description": "The size in dp."
    },
    {
      "name": "filled",
      "type": "boolean",
      "default": "false",
      "description": "Uses the filled icon font."
    }
  ]}
/>

## Buttons

`Button` shows a label with an optional leading icon.

```tsx
import { Android } from 'one/android'

function SaveButton({ save }: { save: () => void }) {
  return <Android.Button label="Save" icon="save" variant="tonal" onPress={save} />
}
```

<PropsTable
  title="Button"
  source="composeTypes.ts#ComposeButtonProps"
  data={[
    {
      "name": "label",
      "required": true,
      "type": "string",
      "description": "The title."
    },
    {
      "name": "onPress",
      "type": "() => void",
      "description": "Runs when tapped."
    },
    {
      "name": "variant",
      "type": "ComposeButtonVariant",
      "default": "\"filled\"",
      "description": "filled, tonal, elevated, outlined, or text."
    },
    {
      "name": "tone",
      "type": "ComposeButtonTone",
      "default": "\"default\"",
      "description": "default, or danger for the error colors."
    },
    {
      "name": "icon",
      "type": "ComposeIconName",
      "description": "A Material Symbol before the label."
    },
    {
      "name": "iconFilled",
      "type": "boolean",
      "default": "false",
      "description": "Uses the filled icon font."
    },
    {
      "name": "disabled",
      "type": "boolean",
      "default": "false",
      "description": "Dims the button and ignores taps."
    }
  ]}
/>

`IconButton`, `FilledIconButton`, `FilledTonalIconButton`, and
`OutlinedIconButton` wrap an `Icon` child.

```tsx
import { Android } from 'one/android'

function EditButton({ edit }: { edit: () => void }) {
  return (
    <Android.IconButton onClick={edit}>
      <Android.Icon name="edit" />
    </Android.IconButton>
  )
}
```

<PropsTable
  title="IconButton"
  source="composeTypes.ts#ComposeIconButtonProps"
  data={[
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The Icon."
    },
    {
      "name": "onClick",
      "type": "() => void",
      "description": "Runs when tapped."
    },
    {
      "name": "enabled",
      "type": "boolean",
      "default": "true",
      "description": "false dims the button and ignores taps."
    },
    {
      "name": "colors",
      "type": "ComposeIconButtonColors",
      "description": "Container and content colors, enabled and disabled."
    }
  ]}
/>

`FloatingActionButton`, `SmallFloatingActionButton`, and
`LargeFloatingActionButton` take an `Icon` in their `.Icon` slot.
`ExtendedFloatingActionButton` also takes `Text` in `.Text`, and `expanded`
shows or hides its text.

```tsx
import { Android } from 'one/android'

function AddButton({ add }: { add: () => void }) {
  return (
    <Android.FloatingActionButton onClick={add}>
      <Android.FloatingActionButton.Icon>
        <Android.Icon name="add" />
      </Android.FloatingActionButton.Icon>
    </Android.FloatingActionButton>
  )
}
```

<PropsTable
  title="FloatingActionButton"
  source="composeTypes.ts#ComposeFloatingActionButtonProps"
  data={[
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The .Icon and, when extended, .Text slots."
    },
    {
      "name": "containerColor",
      "type": "ColorValue",
      "description": "The button color. The theme when unset."
    },
    {
      "name": "onClick",
      "type": "() => void",
      "description": "Runs when tapped."
    }
  ]}
/>

<PropsTable
  title="ExtendedFloatingActionButton"
  source="composeTypes.ts#ComposeExtendedFloatingActionButtonProps"
  data={[
    {
      "name": "expanded",
      "type": "boolean",
      "description": "Shows or hides the text."
    }
  ]}
/>

`ToggleButton`, `IconToggleButton`, `FilledIconToggleButton`, and
`OutlinedIconToggleButton` are the Material 3 toggles.

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function Favorite() {
  const [on, setOn] = useState(false)

  return (
    <Android.ToggleButton checked={on} onCheckedChange={setOn}>
      <Android.Text text="Favorite" />
    </Android.ToggleButton>
  )
}
```

<PropsTable
  title="ToggleButton"
  source="composeTypes.ts#ComposeToggleButtonProps"
  data={[
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The content, such as an Icon."
    },
    {
      "name": "checked",
      "required": true,
      "type": "boolean",
      "description": "Whether the toggle is on."
    },
    {
      "name": "onCheckedChange",
      "type": "(checked: boolean) => void",
      "description": "A tap, with the new value."
    },
    {
      "name": "enabled",
      "type": "boolean",
      "default": "true",
      "description": "false dims the toggle and ignores taps."
    },
    {
      "name": "colors",
      "type": "ComposeToggleButtonColors",
      "description": "Container and content colors, normal, checked, and disabled."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new checked to reset it from outside."
    }
  ]}
/>

## Segmented buttons

`SingleChoiceSegmentedButtonRow` and `MultiChoiceSegmentedButtonRow` hold
`SegmentedButton` children. In a single choice row, pass `selected` and
`onClick`; in a multiple choice row, pass `checked` and `onCheckedChange`.

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function SizeRow() {
  const [size, setSize] = useState('small')

  return (
    <Android.SingleChoiceSegmentedButtonRow>
      <Android.SegmentedButton selected={size === 'small'} onClick={() => setSize('small')}>
        <Android.Text text="Small" />
      </Android.SegmentedButton>
      <Android.SegmentedButton selected={size === 'large'} onClick={() => setSize('large')}>
        <Android.Text text="Large" />
      </Android.SegmentedButton>
    </Android.SingleChoiceSegmentedButtonRow>
  )
}
```

<PropsTable
  title="SegmentedButton"
  source="composeTypes.ts#ComposeSegmentedButtonProps"
  data={[
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The segment label."
    },
    {
      "name": "selected",
      "type": "boolean",
      "description": "Whether the segment is chosen, in a single choice row."
    },
    {
      "name": "onClick",
      "type": "() => void",
      "description": "A tap, in a single choice row."
    },
    {
      "name": "checked",
      "type": "boolean",
      "description": "Whether the segment is on, in a multiple choice row."
    },
    {
      "name": "onCheckedChange",
      "type": "(checked: boolean) => void",
      "description": "A tap, in a multiple choice row."
    },
    {
      "name": "enabled",
      "type": "boolean",
      "default": "true",
      "description": "false dims the segment and ignores taps."
    },
    {
      "name": "colors",
      "type": "ComposeSegmentedButtonColors",
      "description": "Border, content, and container colors, active, inactive, and disabled."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new checked to reset it from outside."
    }
  ]}
/>

## Switch

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function AirplaneMode() {
  const [on, setOn] = useState(false)

  return <Android.Switch label="Airplane mode" isOn={on} onIsOnChange={setOn} />
}
```

<PropsTable
  title="Props"
  source="composeTypes.ts#ComposeSwitchProps"
  data={[
    {
      "name": "isOn",
      "required": true,
      "type": "boolean",
      "description": "Whether the switch is on."
    },
    {
      "name": "onIsOnChange",
      "required": true,
      "type": "(value: boolean) => void",
      "description": "A flip, with the new value."
    },
    {
      "name": "label",
      "type": "string",
      "default": "\"\"",
      "description": "Text before the switch. The whole row toggles."
    },
    {
      "name": "disabled",
      "type": "boolean",
      "default": "false",
      "description": "Dims the switch and ignores taps."
    },
    {
      "name": "colors",
      "type": "ComposeSwitchColors",
      "description": "Thumb, track, border, and icon colors for each state."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new isOn to reset it from outside."
    }
  ]}
/>

## Checkbox, RadioButton

Without a callback, each is read only. Omitted colors use the Material theme.

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function Options() {
  const [agreed, setAgreed] = useState(false)
  const [picked, setPicked] = useState('a')

  return (
    <>
      <Android.Checkbox value={agreed} onCheckedChange={setAgreed} />
      <Android.RadioButton selected={picked === 'a'} onClick={() => setPicked('a')} />
    </>
  )
}
```

<PropsTable
  title="Checkbox"
  source="composeTypes.ts#ComposeCheckboxProps"
  data={[
    {
      "name": "value",
      "required": true,
      "type": "boolean",
      "description": "Whether the box is checked."
    },
    {
      "name": "onCheckedChange",
      "type": "(value: boolean) => void",
      "description": "A tap, with the new value."
    },
    {
      "name": "disabled",
      "type": "boolean",
      "default": "false",
      "description": "Dims the box and ignores taps."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new value to reset it from outside."
    },
    {
      "name": "colors",
      "type": "Readonly<{ checkedColor?: ColorValue disabledCheckedColor?: ColorValue uncheckedColor?: ColorValue disabledUncheckedColor?: ColorValue checkmarkColor?: ColorValue }>",
      "description": "Box and checkmark colors."
    }
  ]}
/>

<PropsTable
  title="RadioButton"
  source="composeTypes.ts#ComposeRadioButtonProps"
  data={[
    {
      "name": "selected",
      "required": true,
      "type": "boolean",
      "description": "Whether the button is chosen."
    },
    {
      "name": "onClick",
      "type": "() => void",
      "description": "A tap. Set selected yourself."
    },
    {
      "name": "disabled",
      "type": "boolean",
      "default": "false",
      "description": "Dims the button and ignores taps."
    },
    {
      "name": "colors",
      "type": "Readonly<{ selectedColor?: ColorValue unselectedColor?: ColorValue disabledSelectedColor?: ColorValue disabledUnselectedColor?: ColorValue }>",
      "description": "Ring and dot colors."
    }
  ]}
/>

## Cards, Surface

`Card`, `ElevatedCard`, and `OutlinedCard` wrap children in the Material 3
card surfaces. `ElevatedCard` takes no `border`. Without one, `Card` has no
border and `OutlinedCard` uses the theme outline.

```tsx
import { Android } from 'one/android'

function Note() {
  return (
    <Android.Card elevation={2} composeStyle={{ padding: 16 }}>
      <Android.Text text="Hello" />
    </Android.Card>
  )
}
```

<PropsTable
  title="Card"
  source="composeTypes.ts#ComposeCardProps"
  data={[
    {
      "name": "colors",
      "type": "ComposeCardColors",
      "description": "{ containerColor, contentColor }."
    },
    {
      "name": "elevation",
      "type": "number",
      "description": "The shadow depth in dp. Zero or more."
    },
    {
      "name": "border",
      "type": "ComposeCardBorder",
      "description": "{ width, color }, width in dp, 1 by default."
    }
  ]}
/>

`Surface` is a Material 3 surface. Round it with
`composeStyle.cornerRadius`. With `onClick` it is clickable, with `selected`
and `onClick` selectable, and with `checked` and `onCheckedChange` toggleable.

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function Tile() {
  const [checked, setChecked] = useState(false)

  return (
    <Android.Surface checked={checked} onCheckedChange={setChecked} composeStyle={{ cornerRadius: 12 }}>
      <Android.Text text="Tile" />
    </Android.Surface>
  )
}
```

<PropsTable
  title="Surface"
  source="composeTypes.ts#ComposeSurfaceProps"
  data={[
    {
      "name": "color",
      "type": "ColorValue",
      "description": "The surface color."
    },
    {
      "name": "contentColor",
      "type": "ColorValue",
      "description": "The color of content on it."
    },
    {
      "name": "tonalElevation",
      "type": "number",
      "description": "Tints the surface by depth, in dp."
    },
    {
      "name": "shadowElevation",
      "type": "number",
      "description": "The shadow depth, in dp."
    },
    {
      "name": "border",
      "type": "ComposeCardBorder",
      "description": "{ width, color }."
    },
    {
      "name": "enabled",
      "type": "boolean",
      "default": "true",
      "description": "false ignores taps."
    },
    {
      "name": "selected",
      "type": "boolean",
      "description": "Makes it selectable, with onClick."
    },
    {
      "name": "checked",
      "type": "boolean",
      "description": "Makes it toggleable, with onCheckedChange."
    },
    {
      "name": "onClick",
      "type": "() => void",
      "description": "Runs when tapped."
    },
    {
      "name": "onCheckedChange",
      "type": "(checked: boolean) => void",
      "description": "A tap, with the new checked value."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new checked to reset it from outside."
    }
  ]}
/>

## ListItem

`ListItem` is a Material 3 row. Put Compose content in its
`.HeadlineContent` slot, and optionally `.OverlineContent`,
`.SupportingContent`, `.LeadingContent`, and `.TrailingContent`.

```tsx
import { Android } from 'one/android'

function InboxRow() {
  return (
    <Android.ListItem>
      <Android.ListItem.HeadlineContent>
        <Android.Text text="Hello" />
      </Android.ListItem.HeadlineContent>
      <Android.ListItem.SupportingContent>
        <Android.Text text="Preview" />
      </Android.ListItem.SupportingContent>
    </Android.ListItem>
  )
}
```

<PropsTable
  title="Props"
  source="composeTypes.ts#ComposeListItemProps"
  data={[
    {
      "name": "colors",
      "type": "ComposeListItemColors",
      "description": "Container and per slot content colors."
    },
    {
      "name": "tonalElevation",
      "type": "number",
      "description": "Tints the row by depth, in dp."
    },
    {
      "name": "shadowElevation",
      "type": "number",
      "description": "The shadow depth, in dp."
    }
  ]}
/>

## Dividers

`HorizontalDivider` and `VerticalDivider` draw Material 3 lines. Give a
vertical divider a height through its parent or `composeStyle`.

```tsx
import { Android } from 'one/android'

function Split() {
  return (
    <Android.Column>
      <Android.Text text="Above" />
      <Android.HorizontalDivider />
      <Android.Text text="Below" />
    </Android.Column>
  )
}
```

<PropsTable
  title="Props"
  source="composeTypes.ts#ComposeDividerProps"
  data={[
    {
      "name": "thickness",
      "type": "number",
      "description": "The line width in dp."
    },
    {
      "name": "color",
      "type": "ColorValue",
      "description": "The line color. The theme when unset."
    }
  ]}
/>

## Badges

`Badge` is a dot, or a count when it has Compose children. `BadgedBox`
puts a `Badge` from its `.Badge` slot at the top end of its content; with
no slot it shows a dot.

```tsx
import { Android } from 'one/android'

function InboxIcon() {
  return (
    <Android.BadgedBox>
      <Android.BadgedBox.Badge>
        <Android.Badge>
          <Android.Text text="3" />
        </Android.Badge>
      </Android.BadgedBox.Badge>
      <Android.Icon name="home" />
    </Android.BadgedBox>
  )
}
```

<PropsTable
  title="Badge"
  source="composeTypes.ts#ComposeBadgeProps"
  data={[
    {
      "name": "containerColor",
      "type": "ColorValue",
      "description": "The badge color."
    },
    {
      "name": "contentColor",
      "type": "ColorValue",
      "description": "The count color."
    }
  ]}
/>

## Chips

`AssistChip`, `FilterChip`, `InputChip`, and `SuggestionChip` are the
Material 3 chips. Each takes its label in a `.Label` slot: `AssistChip` and
`FilterChip` also have `.LeadingIcon` and `.TrailingIcon`, `InputChip` has
`.Avatar` and `.TrailingIcon`, and `SuggestionChip` has `.Icon`. Every chip
takes `enabled`, `onClick`, `elevation` in dp, `border` (`{ width, color }`),
and `colors`. A tap calls `onClick`; set the next `selected` yourself.

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function Filters() {
  const [on, setOn] = useState(false)

  return (
    <Android.FilterChip selected={on} onClick={() => setOn(!on)}>
      <Android.FilterChip.Label>
        <Android.Text text="Filter" />
      </Android.FilterChip.Label>
    </Android.FilterChip>
  )
}
```

<PropsTable
  title="AssistChip"
  source="composeTypes.ts#ComposeAssistChipProps"
  data={[
    {
      "name": "colors",
      "type": "ComposeAssistChipColors",
      "description": "Container, label, and icon colors."
    }
  ]}
/>

<PropsTable
  title="FilterChip"
  source="composeTypes.ts#ComposeFilterChipProps"
  data={[
    {
      "name": "selected",
      "required": true,
      "type": "boolean",
      "description": "Whether the filter is on."
    },
    {
      "name": "colors",
      "type": "ComposeFilterChipColors",
      "description": "Container, label, and icon colors, normal and selected."
    }
  ]}
/>

<PropsTable
  title="InputChip"
  source="composeTypes.ts#ComposeInputChipProps"
  data={[
    {
      "name": "selected",
      "type": "boolean",
      "default": "false",
      "description": "Whether the chip is selected."
    },
    {
      "name": "colors",
      "type": "ComposeInputChipColors",
      "description": "Container, label, and icon colors, normal and selected."
    }
  ]}
/>

<PropsTable
  title="SuggestionChip"
  source="composeTypes.ts#ComposeSuggestionChipProps"
  data={[
    {
      "name": "colors",
      "type": "ComposeSuggestionChipColors",
      "description": "Container, label, and icon colors."
    }
  ]}
/>

## TextField

`TextField` edits `text`, which is a string or a handle from
`useNativeState`. For a field on every platform, use
[UI.TextInput](text-input.md).

```tsx
import { useNativeState } from 'one'
import { Android } from 'one/android'

function Name() {
  const name = useNativeState('')

  return (
    <Android.TextField
      text={name}
      onTextChange={(value) => name.set(value)}
      label="Name"
      variant="outlined"
    />
  )
}
```

<PropsTable
  title="Props"
  source="composeTypes.ts#ComposeTextFieldProps"
  data={[
    {
      "name": "text",
      "required": true,
      "type": "string | NativeState<string>",
      "description": "The text, or a native state handle."
    },
    {
      "name": "onTextChange",
      "required": true,
      "type": "(value: string) => void",
      "description": "An edit, with the new text."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new text to reset it from outside."
    },
    {
      "name": "label",
      "type": "string",
      "description": "The floating label."
    },
    {
      "name": "placeholder",
      "type": "string",
      "description": "Shown while empty."
    },
    {
      "name": "disabled",
      "type": "boolean",
      "default": "false",
      "description": "Dims the field and blocks editing."
    },
    {
      "name": "variant",
      "type": "ComposeTextFieldVariant",
      "default": "\"filled\"",
      "description": "filled or outlined."
    },
    {
      "name": "keyboardType",
      "type": "ComposeTextFieldKeyboardType",
      "default": "\"default\"",
      "description": "default, number, decimal, email, password, phone, or url."
    },
    {
      "name": "secureText",
      "type": "boolean",
      "default": "false",
      "description": "Hides the text."
    },
    {
      "name": "focused",
      "type": "boolean",
      "description": "Whether the field has focus, controlled."
    },
    {
      "name": "focusRevision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new focused to apply it."
    },
    {
      "name": "onFocusChange",
      "type": "(focused: boolean) => void",
      "description": "Focus moved."
    },
    {
      "name": "imeAction",
      "type": "ComposeTextFieldImeAction",
      "description": "The keyboard action: default, none, go, search, send, previous, next, or done."
    },
    {
      "name": "onSubmit",
      "type": "() => void",
      "description": "The keyboard action key was pressed."
    },
    {
      "name": "maxLength",
      "type": "number",
      "description": "The most characters allowed."
    },
    {
      "name": "multiline",
      "type": "boolean",
      "default": "false",
      "description": "Allows line breaks."
    },
    {
      "name": "capitalization",
      "type": "ComposeTextFieldCapitalization",
      "description": "none, characters, words, or sentences."
    },
    {
      "name": "autoCorrect",
      "type": "boolean",
      "description": "Whether the keyboard corrects words."
    },
    {
      "name": "textAlign",
      "type": "ComposeTextAlign",
      "description": "How the text aligns."
    }
  ]}
/>

## Slider

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function Volume() {
  const [value, setValue] = useState(0.5)

  return <Android.Slider value={value} onValueChange={setValue} step={0.1} />
}
```

<PropsTable
  title="Props"
  source="composeTypes.ts#ComposeSliderProps"
  data={[
    {
      "name": "value",
      "required": true,
      "type": "number",
      "description": "The current value."
    },
    {
      "name": "onValueChange",
      "required": true,
      "type": "(value: number) => void",
      "description": "A drag, with the new value."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new value to reset it from outside."
    },
    {
      "name": "minimumValue",
      "type": "number",
      "default": "0",
      "description": "The low end of the track."
    },
    {
      "name": "maximumValue",
      "type": "number",
      "default": "1",
      "description": "The high end of the track."
    },
    {
      "name": "lowerLimit",
      "type": "number",
      "description": "The lowest the thumb may go. The track still spans the full range."
    },
    {
      "name": "upperLimit",
      "type": "number",
      "description": "The highest the thumb may go."
    },
    {
      "name": "step",
      "type": "number",
      "default": "0",
      "description": "The increment. 0 is continuous."
    },
    {
      "name": "disabled",
      "type": "boolean",
      "default": "false",
      "description": "Dims the slider and ignores drags."
    },
    {
      "name": "colors",
      "type": "Readonly<{ thumbColor?: ColorValue activeTrackColor?: ColorValue inactiveTrackColor?: ColorValue activeTickColor?: ColorValue inactiveTickColor?: ColorValue }>",
      "description": "Thumb, track, and tick colors."
    }
  ]}
/>

## DatePicker, TimePicker

`DatePicker` is the Material 3 calendar and `TimePicker` is the clock dial.
Both are controlled by a `Date`. DatePicker changes the calendar day in the
device time zone and keeps the time of day. TimePicker changes the hour and
minute, keeps the day, and sets seconds to zero.

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function When() {
  const [when, setWhen] = useState(() => new Date())

  return (
    <>
      <Android.DatePicker selection={when} onSelectionChange={setWhen} minimumDate={new Date(2026, 0, 1)} />
      <Android.TimePicker selection={when} onSelectionChange={setWhen} is24Hour />
    </>
  )
}
```

<PropsTable
  title="DatePicker"
  source="composeTypes.ts#ComposeDatePickerProps"
  data={[
    {
      "name": "selection",
      "required": true,
      "type": "Date",
      "description": "The selected day."
    },
    {
      "name": "onSelectionChange",
      "required": true,
      "type": "(value: Date) => void",
      "description": "A tapped or typed day, with the time of day kept."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new value to reset it from outside."
    },
    {
      "name": "minimumDate",
      "type": "Date",
      "description": "The earliest selectable day. Earlier days and years are disabled."
    },
    {
      "name": "maximumDate",
      "type": "Date",
      "description": "The latest selectable day."
    },
    {
      "name": "variant",
      "type": "'picker' | 'input'",
      "default": "'picker'",
      "description": "The calendar grid or a text field."
    },
    {
      "name": "showModeToggle",
      "type": "boolean",
      "default": "true",
      "description": "Shows the button that switches variant."
    },
    {
      "name": "color",
      "type": "ColorValue",
      "description": "Tints the title, headline, selected day, and today border."
    },
    {
      "name": "colors",
      "type": "ComposeDatePickerColors",
      "description": "Per-element colors; these win over color."
    }
  ]}
/>

<PropsTable
  title="TimePicker"
  source="composeTypes.ts#ComposeTimePickerProps"
  data={[
    {
      "name": "selection",
      "required": true,
      "type": "Date",
      "description": "The selected time of day."
    },
    {
      "name": "onSelectionChange",
      "required": true,
      "type": "(value: Date) => void",
      "description": "A new hour or minute, with the day kept."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new value to reset it from outside."
    },
    {
      "name": "is24Hour",
      "type": "boolean",
      "description": "A 24 hour clock. Defaults to the device setting."
    },
    {
      "name": "variant",
      "type": "'picker' | 'input'",
      "default": "'picker'",
      "description": "The clock dial or hour and minute fields."
    },
    {
      "name": "color",
      "type": "ColorValue",
      "description": "Tints the selector, selected field, and dial."
    },
    {
      "name": "colors",
      "type": "ComposeTimePickerColors",
      "description": "Per-element colors; these win over color."
    }
  ]}
/>

`DatePickerDialog` and `TimePickerDialog` take the same props without
`onSelectionChange` and `revision`. Each opening starts from `selection`; the
confirm button reports the chosen value.

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function PickDay() {
  const [open, setOpen] = useState(false)
  const [day, setDay] = useState(() => new Date())

  return (
    <>
      <Android.Button label="Pick a day" onPress={() => setOpen(true)} />
      {open ? (
        <Android.DatePickerDialog
          selection={day}
          visible={open}
          onConfirm={(value) => {
            setDay(value)
            setOpen(false)
          }}
          onDismiss={() => setOpen(false)}
        />
      ) : null}
    </>
  )
}
```

<PropsTable
  title="DatePickerDialog, TimePickerDialog"
  source="composeTypes.ts#ComposeDatePickerDialogProps"
  data={[
    {
      "name": "visible",
      "required": true,
      "type": "boolean",
      "description": "Whether the dialog shows."
    },
    {
      "name": "onConfirm",
      "required": true,
      "type": "(value: Date) => void",
      "description": "The confirm button, with the chosen value."
    },
    {
      "name": "onDismiss",
      "required": true,
      "type": "() => void",
      "description": "Dismissed by the button, a tap outside, or back."
    },
    {
      "name": "confirmLabel",
      "type": "string",
      "description": "The confirm button title. Defaults to the system OK."
    },
    {
      "name": "dismissLabel",
      "type": "string",
      "description": "The dismiss button title. Defaults to the system Cancel."
    }
  ]}
/>

## Date ranges

`DateRangePicker` and `DateRangePickerDialog` take optional
`initialStartDate` and `initialEndDate` ISO strings. Omit both for an empty
selection, or omit the end for a partial range. An end requires a start and
must fall on or after it. Dates are calendar days at UTC midnight.
`selectableDates={{ start, end }}` takes optional `Date` bounds that the
initial selection must fall within.

Both take `variant` (`picker` or `input`), `showVariantToggle`, `showTitle`,
`showHeadline` (all default true), `color`, and `elementColors` with the
DatePicker color keys. `onDateRangeSelected({ start, end })` receives
`Date | null` per endpoint. The inline picker reports its initial range and
each change; the dialog reports only a confirmed complete range, needs
`onDismissRequest`, and mounts to present. An incomplete selection disables
confirmation.

```tsx
import { Android } from 'one/android'

function Stay() {
  return (
    <Android.DateRangePicker
      initialStartDate="2026-10-12"
      initialEndDate="2026-10-14"
      onDateRangeSelected={(range) => console.log(range.start, range.end)}
      style={{ height: 500 }}
    />
  )
}
```

<PropsTable
  title="DateRangePicker"
  source="composeTypes.ts#ComposeDateRangePickerProps"
  data={[
    {
      "name": "initialStartDate",
      "type": "string | null",
      "description": "The first selected day, as an ISO string."
    },
    {
      "name": "initialEndDate",
      "type": "string | null",
      "description": "The last selected day. Needs a start."
    },
    {
      "name": "onDateRangeSelected",
      "type": "(range: ComposeDateRangeSelection) => void",
      "description": "The initial range and each change."
    },
    {
      "name": "variant",
      "type": "'picker' | 'input'",
      "description": "The calendar or text fields."
    },
    {
      "name": "showVariantToggle",
      "type": "boolean",
      "description": "Shows the button that switches variant."
    },
    {
      "name": "showTitle",
      "type": "boolean",
      "description": "Shows the title."
    },
    {
      "name": "showHeadline",
      "type": "boolean",
      "description": "Shows the headline."
    },
    {
      "name": "color",
      "type": "ColorValue",
      "description": "Tints the picker."
    },
    {
      "name": "elementColors",
      "type": "ComposeDatePickerColors",
      "description": "Per-element colors."
    },
    {
      "name": "selectableDates",
      "type": "{ start?: Date; end?: Date }",
      "description": "Bounds the selectable days."
    }
  ]}
/>

<PropsTable
  title="DateRangePickerDialog"
  source="composeTypes.ts#ComposeDateRangePickerDialogProps"
  data={[
    {
      "name": "confirmButtonLabel",
      "type": "string",
      "description": "The confirm button title. Defaults to the system label."
    },
    {
      "name": "dismissButtonLabel",
      "type": "string",
      "description": "The dismiss button title. Defaults to the system label."
    },
    {
      "name": "onDismissRequest",
      "required": true,
      "type": "() => void",
      "description": "Dismissed by the button, a tap outside, or back."
    }
  ]}
/>

## AlertDialog, Dialog

`AlertDialog` shows a confirmation while `visible` is true. `Dialog` shows
its children in a dialog window.

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function DeleteFile({ remove }: { remove: () => void }) {
  const [open, setOpen] = useState(false)

  return (
    <>
      <Android.Button label="Delete" tone="danger" onPress={() => setOpen(true)} />
      <Android.AlertDialog
        visible={open}
        title="Delete file?"
        message="This cannot be undone."
        confirmLabel="Delete"
        dismissLabel="Cancel"
        onConfirm={() => {
          remove()
          setOpen(false)
        }}
        onDismiss={() => setOpen(false)}
      />
    </>
  )
}
```

<PropsTable
  title="AlertDialog"
  source="composeTypes.ts#ComposeAlertDialogProps"
  data={[
    {
      "name": "visible",
      "required": true,
      "type": "boolean",
      "description": "Whether the dialog shows."
    },
    {
      "name": "title",
      "type": "string",
      "description": "The headline."
    },
    {
      "name": "message",
      "type": "string",
      "description": "The body text."
    },
    {
      "name": "confirmLabel",
      "required": true,
      "type": "string",
      "description": "The confirm button title."
    },
    {
      "name": "dismissLabel",
      "type": "string",
      "description": "The dismiss button title. No button when unset."
    },
    {
      "name": "onConfirm",
      "required": true,
      "type": "() => void",
      "description": "The confirm button was tapped."
    },
    {
      "name": "onDismiss",
      "required": true,
      "type": "() => void",
      "description": "Dismissed by the button, a tap outside, or back."
    }
  ]}
/>

<PropsTable
  title="Dialog"
  source="composeTypes.ts#ComposeDialogProps"
  data={[
    {
      "name": "visible",
      "required": true,
      "type": "boolean",
      "description": "Whether the dialog shows."
    },
    {
      "name": "onDismiss",
      "required": true,
      "type": "() => void",
      "description": "A tap outside or back asked to close it."
    }
  ]}
/>

`BasicAlertDialog` mounts a Material 3 dialog while it is in the React
tree. Its optional `onDismissRequest` reports back or outside taps; remove
the component to close it. Unlike `Dialog`, it takes no `visible` prop.

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function CustomDialog() {
  const [open, setOpen] = useState(true)

  return (
    open && (
      <Android.BasicAlertDialog onDismissRequest={() => setOpen(false)}>
        <Android.Column composeStyle={{ padding: 24, backgroundColor: '#ffffff' }}>
          <Android.Text text="Custom dialog content" />
          <Android.Button label="Close" onPress={() => setOpen(false)} />
        </Android.Column>
      </Android.BasicAlertDialog>
    )
  )
}
```

<PropsTable
  title="BasicAlertDialog"
  source="composeTypes.ts#ComposeBasicAlertDialogProps"
  data={[
    {
      "name": "onDismissRequest",
      "type": "() => void",
      "description": "Back or an outside tap asked to close it."
    },
    {
      "name": "properties",
      "type": "Readonly<{ dismissOnBackPress?: boolean dismissOnClickOutside?: boolean usePlatformDefaultWidth?: boolean decorFitsSystemWindows?: boolean }>",
      "description": "Dialog behavior. Every field defaults to true."
    }
  ]}
/>

## Progress and loading

`ProgressIndicator` is circular unless `variant` says otherwise.
`LinearProgressIndicator`, `CircularProgressIndicator`,
`LinearWavyProgressIndicator`, and `CircularWavyProgressIndicator` fix the
variant. Leave `progress` unset for an indeterminate indicator.

```tsx
import { Android } from 'one/android'

function Loading({ done }: { done: number }) {
  return (
    <>
      <Android.ProgressIndicator variant="linear" progress={done} />
      <Android.ProgressIndicator />
    </>
  )
}
```

<PropsTable
  title="ProgressIndicator"
  source="composeTypes.ts#ComposeProgressIndicatorProps"
  data={[
    {
      "name": "variant",
      "type": "ComposeProgressVariant",
      "default": "\"circular\"",
      "description": "linear, circular, linearWavy, or circularWavy."
    },
    {
      "name": "progress",
      "type": "number | null",
      "description": "From 0 to 1. Unset spins."
    },
    {
      "name": "color",
      "type": "ColorValue",
      "description": "The indicator color."
    },
    {
      "name": "trackColor",
      "type": "ColorValue",
      "description": "The track color."
    },
    {
      "name": "strokeCap",
      "type": "ComposeProgressStrokeCap",
      "description": "round, butt, or square. Linear and circular."
    },
    {
      "name": "gapSize",
      "type": "number",
      "description": "The gap between indicator and track, in dp."
    },
    {
      "name": "strokeWidth",
      "type": "number",
      "description": "The line width, in dp. Circular."
    },
    {
      "name": "drawStopIndicator",
      "type": "ComposeProgressStopIndicator",
      "description": "The end dot of a determinate linear bar: { color, strokeCap, stopSize }."
    },
    {
      "name": "stopSize",
      "type": "number",
      "description": "The end dot size, in dp. Linear wavy."
    },
    {
      "name": "amplitude",
      "type": "number",
      "description": "The wave height. Wavy."
    },
    {
      "name": "wavelength",
      "type": "number",
      "description": "The wave length, in dp. Wavy."
    },
    {
      "name": "waveSpeed",
      "type": "number",
      "description": "How fast the wave moves. Wavy."
    }
  ]}
/>

`LoadingIndicator` and `ContainedLoadingIndicator` are the Material 3
expressive loading shapes, with `progress` and `color`; the contained one
adds `containerColor`.

```tsx
import { Android } from 'one/android'

function Busy() {
  return <Android.LoadingIndicator color="#6750a4" />
}
```

<PropsTable
  title="LoadingIndicator"
  source="composeTypes.ts#ComposeLoadingIndicatorProps"
  data={[
    {
      "name": "progress",
      "type": "number | null",
      "description": "From 0 to 1. Unset animates."
    },
    {
      "name": "color",
      "type": "ColorValue",
      "description": "The shape color."
    }
  ]}
/>

## LazyColumn, LazyRow

`LazyColumn` scrolls children vertically and `LazyRow` horizontally. Each
child is a lazy item, and only the items in view compose. Give a column a
bounded height and a row a bounded width; items size themselves.

```tsx
import { Android } from 'one/android'

function Feed({ items }: { items: { id: string; title: string }[] }) {
  return (
    <Android.LazyColumn
      style={{ height: 320 }}
      verticalArrangement={{ spacedBy: 8 }}
      contentPadding={{ top: 8, bottom: 8 }}
    >
      {items.map((item) => (
        <Android.Text key={item.id} text={item.title} />
      ))}
    </Android.LazyColumn>
  )
}
```

<PropsTable
  title="LazyColumn"
  source="composeTypes.ts#ComposeLazyColumnProps"
  data={[
    {
      "name": "verticalArrangement",
      "type": "ComposeVerticalArrangement | Readonly<{ spacedBy: number }>",
      "default": "\"top\"",
      "description": "A preset, or { spacedBy } for a gap in dp."
    },
    {
      "name": "horizontalAlignment",
      "type": "'start' | 'end' | 'center'",
      "default": "'start'",
      "description": "How items sit across the column."
    },
    {
      "name": "contentPadding",
      "type": "ComposeLazyContentPadding",
      "description": "Inset around the items, in dp."
    }
  ]}
/>

<PropsTable
  title="LazyRow"
  source="composeTypes.ts#ComposeLazyRowProps"
  data={[
    {
      "name": "horizontalArrangement",
      "type": "ComposeHorizontalArrangement | Readonly<{ spacedBy: number }>",
      "default": "\"start\"",
      "description": "A preset, or { spacedBy } for a gap in dp."
    },
    {
      "name": "verticalAlignment",
      "type": "'top' | 'bottom' | 'center'",
      "default": "'top'",
      "description": "How items sit across the row."
    },
    {
      "name": "contentPadding",
      "type": "ComposeLazyContentPadding",
      "description": "Inset around the items, in dp."
    }
  ]}
/>

<PropsTable
  title="LazyContentPadding"
  source="composeTypes.ts#ComposeLazyContentPadding"
  data={[
    {
      "name": "start",
      "type": "number",
      "description": "Leading inset, in dp."
    },
    {
      "name": "top",
      "type": "number",
      "description": "Top inset, in dp."
    },
    {
      "name": "end",
      "type": "number",
      "description": "Trailing inset, in dp."
    },
    {
      "name": "bottom",
      "type": "number",
      "description": "Bottom inset, in dp."
    }
  ]}
/>

## Image

`Image` draws a bundled asset or a URI through Compose. Size it with
`composeStyle` width and height; the bitmap scales inside those bounds.

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function Photo({ fileUri }: { fileUri: string }) {
  const [loaded, setLoaded] = useState(false)

  return (
    <Android.Image
      source={{ uri: fileUri }}
      contentScale="crop"
      contentDescription="A mountain at sunset"
      composeStyle={{ width: 160, height: 100 }}
      onLoad={() => setLoaded(true)}
      onError={(error) => console.log(error, loaded)}
    />
  )
}
```

<PropsTable
  title="Image"
  source="composeTypes.ts#ComposeImageProps"
  data={[
    {
      "name": "source",
      "required": true,
      "type": "ComposeImageSource",
      "description": "A bundled asset id or { uri }."
    },
    {
      "name": "contentScale",
      "type": "ComposeImageContentScale",
      "default": "'fit'",
      "description": "fit, crop, fillBounds, fillWidth, fillHeight, inside, or none."
    },
    {
      "name": "alignment",
      "type": "ComposeContentAlignment",
      "default": "'center'",
      "description": "Where the image sits inside its bounds."
    },
    {
      "name": "contentDescription",
      "type": "string | null",
      "description": "Spoken to screen readers. Null marks a decorative image."
    },
    {
      "name": "tint",
      "type": "ColorValue",
      "description": "A color applied to every non-transparent pixel."
    },
    {
      "name": "alpha",
      "type": "number",
      "default": "1",
      "description": "Opacity, from 0 to 1."
    },
    {
      "name": "onLoad",
      "type": "() => void",
      "description": "The image decoded and drew."
    },
    {
      "name": "onError",
      "type": "(message: string) => void",
      "description": "The image failed to load, with the reason."
    }
  ]}
/>

## Snackbar

`SnackbarHost` shows Material 3 snackbars. Its `ref` exposes
`showSnackbar`, which resolves `'actionPerformed'` when the user taps the
action and `'dismissed'` when the snackbar times out or is dismissed. Calls
queue behind the visible snackbar. A `Snackbar` child styles the shown
snackbars.

```tsx
import { useRef } from 'react'
import { type ComposeSnackbarHostRef } from 'one'
import { Android } from 'one/android'

function Saver() {
  const host = useRef<ComposeSnackbarHostRef>(null)

  async function save() {
    const result = await host.current?.showSnackbar({ message: 'File saved', actionLabel: 'Undo' })
    console.log(result)
  }

  return (
    <>
      <Android.Button label="Save" onPress={() => void save()} />
      <Android.SnackbarHost ref={host}>
        <Android.Snackbar containerColor="#1b1b1f" />
      </Android.SnackbarHost>
    </>
  )
}
```

<PropsTable
  title="SnackbarHost"
  source="composeTypes.ts#ComposeSnackbarHostProps"
  data={[
    {
      "name": "children",
      "type": "ReactNode",
      "description": "The host content, including one Snackbar that styles the shown snackbars."
    },
    {
      "name": "accessibilityRole",
      "type": "ComposeAccessibilityRole",
      "description": "The accessibility role."
    },
    {
      "name": "style",
      "type": "StyleProp<ViewStyle>",
      "description": "The outer style. Nested nodes use composeStyle instead."
    },
    {
      "name": "composeStyle",
      "type": "ComposeStyle",
      "description": "Compose layout for this node."
    }
  ]}
/>

<PropsTable
  title="Snackbar"
  source="composeTypes.ts#ComposeSnackbarProps"
  data={[
    {
      "name": "containerColor",
      "type": "ColorValue",
      "description": "The snackbar background."
    },
    {
      "name": "contentColor",
      "type": "ColorValue",
      "description": "The message text color."
    },
    {
      "name": "actionColor",
      "type": "ColorValue",
      "description": "The action button container color."
    },
    {
      "name": "actionContentColor",
      "type": "ColorValue",
      "description": "The action button label color."
    },
    {
      "name": "dismissActionContentColor",
      "type": "ColorValue",
      "description": "The dismiss icon color."
    },
    {
      "name": "actionOnNewLine",
      "type": "boolean",
      "default": "false",
      "description": "Puts a long action label under the message."
    }
  ]}
/>

<PropsTable
  title="SnackbarShowOptions"
  source="composeTypes.ts#ComposeSnackbarShowOptions"
  data={[
    {
      "name": "message",
      "required": true,
      "type": "string",
      "description": "The message body."
    },
    {
      "name": "actionLabel",
      "type": "string",
      "description": "The action button label. No button when unset."
    },
    {
      "name": "withDismissAction",
      "type": "boolean",
      "default": "false",
      "description": "Shows a trailing close button."
    },
    {
      "name": "duration",
      "type": "ComposeSnackbarDuration",
      "description": "short, long, or indefinite. Short without an action, indefinite with one."
    }
  ]}
/>

## ModalBottomSheet

`ModalBottomSheet` presents its children in a Material 3 modal sheet.
Mounting shows it; `onDismissRequest` fires on a swipe, back press, or
scrim tap, and the parent unmounts it. The `ref` hides the sheet with an
animation through `hide`, which resolves when the sheet is hidden.

```tsx
import { useRef, useState } from 'react'
import { type ComposeModalBottomSheetRef } from 'one'
import { Android } from 'one/android'

function Sheet() {
  const [open, setOpen] = useState(false)
  const sheet = useRef<ComposeModalBottomSheetRef>(null)

  return (
    <>
      <Android.Button label="Open" onPress={() => setOpen(true)} />
      {open ? (
        <Android.ModalBottomSheet ref={sheet} onDismissRequest={() => setOpen(false)}>
          <Android.Text text="Sheet body" />
          <Android.Button label="Hide" onPress={() => void sheet.current?.hide()} />
        </Android.ModalBottomSheet>
      ) : null}
    </>
  )
}
```

<PropsTable
  title="ModalBottomSheet"
  source="composeTypes.ts#ComposeModalBottomSheetProps"
  data={[
    {
      "name": "onDismissRequest",
      "required": true,
      "type": "() => void",
      "description": "A swipe, back press, or scrim tap asked to close it."
    },
    {
      "name": "skipPartiallyExpanded",
      "type": "boolean",
      "default": "false",
      "description": "Opens the sheet full screen."
    },
    {
      "name": "initialFullyExpanded",
      "type": "boolean",
      "default": "false",
      "description": "Starts fully expanded. Ignored with skipPartiallyExpanded."
    },
    {
      "name": "scrimColor",
      "type": "ColorValue",
      "description": "The overlay behind the sheet."
    },
    {
      "name": "showDragHandle",
      "type": "boolean",
      "default": "true",
      "description": "Shows the default handle. Ignored with a DragHandle slot."
    },
    {
      "name": "sheetGesturesEnabled",
      "type": "boolean",
      "default": "true",
      "description": "Swipe to dismiss and drag gestures."
    },
    {
      "name": "properties",
      "type": "ComposeModalBottomSheetProperties",
      "description": "Back press and scrim dismissal behavior."
    }
  ]}
/>

<PropsTable
  title="ModalBottomSheetProperties"
  source="composeTypes.ts#ComposeModalBottomSheetProperties"
  data={[
    {
      "name": "shouldDismissOnClickOutside",
      "type": "boolean",
      "default": "true",
      "description": "A scrim tap calls onDismissRequest."
    }
  ]}
/>

A custom drag handle replaces the default one:

```tsx
import { Android } from 'one/android'

function HandleSheet({ close }: { close: () => void }) {
  return (
    <Android.ModalBottomSheet onDismissRequest={close}>
      <Android.ModalBottomSheet.DragHandle>
        <Android.Text text="Grabber" />
      </Android.ModalBottomSheet.DragHandle>
      <Android.Text text="Sheet body" />
    </Android.ModalBottomSheet>
  )
}
```

## NavigationBar

`NavigationBar` is the Material 3 bottom bar. Its children are
`NavigationBarItem` destinations, which spread evenly across the bar. The
parent owns selection: each item reports `selected`, and `onClick` moves it.

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function Tabs() {
  const [tab, setTab] = useState('home')

  return (
    <Android.NavigationBar>
      <Android.NavigationBarItem selected={tab === 'home'} onClick={() => setTab('home')} label="Home" icon="home" />
      <Android.NavigationBarItem selected={tab === 'search'} onClick={() => setTab('search')} label="Search" icon="search" />
    </Android.NavigationBar>
  )
}
```

<PropsTable
  title="NavigationBar"
  source="composeTypes.ts#ComposeNavigationBarProps"
  data={[
    {
      "name": "containerColor",
      "type": "ColorValue",
      "description": "The bar background."
    },
    {
      "name": "contentColor",
      "type": "ColorValue",
      "description": "The default icon and label color."
    },
    {
      "name": "tonalElevation",
      "type": "number",
      "description": "The tonal elevation, in dp."
    }
  ]}
/>

<PropsTable
  title="NavigationBarItem"
  source="composeTypes.ts#ComposeNavigationBarItemProps"
  data={[
    {
      "name": "selected",
      "required": true,
      "type": "boolean",
      "description": "This destination is the current one."
    },
    {
      "name": "onClick",
      "required": true,
      "type": "() => void",
      "description": "The item was tapped."
    },
    {
      "name": "label",
      "type": "string",
      "description": "The text under the icon."
    },
    {
      "name": "icon",
      "required": true,
      "type": "ComposeIconName",
      "description": "A Material Symbols icon name."
    },
    {
      "name": "iconFilled",
      "type": "boolean",
      "default": "false",
      "description": "Uses the filled icon font."
    },
    {
      "name": "enabled",
      "type": "boolean",
      "default": "true",
      "description": "A disabled item ignores taps."
    },
    {
      "name": "alwaysShowLabel",
      "type": "boolean",
      "default": "true",
      "description": "Shows the label when unselected."
    },
    {
      "name": "colors",
      "type": "ComposeNavigationBarItemColors",
      "description": "Icon, label and indicator colors."
    }
  ]}
/>

<PropsTable
  title="NavigationBarItemColors"
  source="composeTypes.ts#ComposeNavigationBarItemColors"
  data={[
    {
      "name": "selectedIconColor",
      "type": "ColorValue",
      "description": "The selected icon color."
    },
    {
      "name": "selectedTextColor",
      "type": "ColorValue",
      "description": "The selected label color."
    },
    {
      "name": "indicatorColor",
      "type": "ColorValue",
      "description": "The selection pill color."
    },
    {
      "name": "unselectedIconColor",
      "type": "ColorValue",
      "description": "The unselected icon color."
    },
    {
      "name": "unselectedTextColor",
      "type": "ColorValue",
      "description": "The unselected label color."
    },
    {
      "name": "disabledIconColor",
      "type": "ColorValue",
      "description": "The disabled icon color."
    },
    {
      "name": "disabledTextColor",
      "type": "ColorValue",
      "description": "The disabled label color."
    }
  ]}
/>

## SearchBar, DockedSearchBar

`SearchBar` is the Material 3 search field. `query` is controlled text,
`expanded` opens the results list, and children render as the expanded
content. `onSearch` fires when the user submits the query. Leading and
trailing icons go in slots; Material 3 swaps the leading search icon for a
back arrow while expanded. `DockedSearchBar` takes the same props, and its
results open under the field instead of covering the screen.

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function Search({ results, runSearch }: { results: { id: string; title: string }[]; runSearch: (query: string) => void }) {
  const [query, setQuery] = useState('')
  const [expanded, setExpanded] = useState(false)

  return (
    <Android.SearchBar
      query={query}
      onQueryChange={setQuery}
      expanded={expanded}
      onExpandedChange={setExpanded}
      placeholder="Search items"
      onSearch={runSearch}
    >
      <Android.SearchBar.LeadingIcon>
        <Android.Icon name="search" />
      </Android.SearchBar.LeadingIcon>
      {results.map((result) => (
        <Android.Text key={result.id} text={result.title} />
      ))}
    </Android.SearchBar>
  )
}
```

<PropsTable
  title="SearchBar, DockedSearchBar"
  source="composeTypes.ts#ComposeSearchBarProps"
  data={[
    {
      "name": "query",
      "required": true,
      "type": "string",
      "description": "The controlled search text."
    },
    {
      "name": "onQueryChange",
      "required": true,
      "type": "(value: string) => void",
      "description": "The text changed."
    },
    {
      "name": "revision",
      "type": "number",
      "description": "Bump to force the native text to the query."
    },
    {
      "name": "expanded",
      "required": true,
      "type": "boolean",
      "description": "The results list is open."
    },
    {
      "name": "onExpandedChange",
      "required": true,
      "type": "(expanded: boolean) => void",
      "description": "A tap or back press asked to expand or collapse."
    },
    {
      "name": "expandedRevision",
      "type": "number",
      "description": "Bump to force native expansion to expanded."
    },
    {
      "name": "placeholder",
      "type": "string",
      "description": "The hint shown when the query is empty."
    },
    {
      "name": "enabled",
      "type": "boolean",
      "default": "true",
      "description": "A disabled bar ignores input."
    },
    {
      "name": "onSearch",
      "type": "(query: string) => void",
      "description": "The user submitted the query."
    },
    {
      "name": "containerColor",
      "type": "ColorValue",
      "description": "The bar background."
    }
  ]}
/>

## DropdownMenu, ExposedDropdownMenuBox

`DropdownMenu` is the Material 3 popup menu. Put it beside its anchor in a
`Box`; its children are `DropdownMenuItem` rows. The parent owns expansion:
`expanded` opens it, and `onDismissRequest` fires on an outside tap or back
press. `ExposedDropdownMenuBox` is the anchored text-field form: a read-only
field shows `value`, tapping it opens the same items, and picking one
usually writes the value and collapses.

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function Menus({ edit, share }: { edit: () => void; share: () => void }) {
  const [open, setOpen] = useState(false)
  const [boxOpen, setBoxOpen] = useState(false)
  const [size, setSize] = useState('Medium')

  return (
    <>
      <Android.Box>
        <Android.Button label="Open menu" onPress={() => setOpen(true)} />
        <Android.DropdownMenu expanded={open} onDismissRequest={() => setOpen(false)}>
          <Android.DropdownMenuItem text="Edit" onClick={edit} leadingIcon="edit" />
          <Android.DropdownMenuItem text="Share" onClick={share} leadingIcon="share" />
        </Android.DropdownMenu>
      </Android.Box>
      <Android.ExposedDropdownMenuBox expanded={boxOpen} onExpandedChange={setBoxOpen} value={size} placeholder="Size">
        {['Small', 'Medium', 'Large'].map((option) => (
          <Android.DropdownMenuItem
            key={option}
            text={option}
            onClick={() => {
              setSize(option)
              setBoxOpen(false)
            }}
          />
        ))}
      </Android.ExposedDropdownMenuBox>
    </>
  )
}
```

<PropsTable
  title="DropdownMenu"
  source="composeTypes.ts#ComposeDropdownMenuProps"
  data={[
    {
      "name": "expanded",
      "required": true,
      "type": "boolean",
      "description": "The menu is open."
    },
    {
      "name": "onDismissRequest",
      "required": true,
      "type": "() => void",
      "description": "An outside tap or back press asked to close it."
    },
    {
      "name": "containerColor",
      "type": "ColorValue",
      "description": "The menu background."
    }
  ]}
/>

<PropsTable
  title="DropdownMenuItem"
  source="composeTypes.ts#ComposeDropdownMenuItemProps"
  data={[
    {
      "name": "text",
      "required": true,
      "type": "string",
      "description": "The row label."
    },
    {
      "name": "onClick",
      "required": true,
      "type": "() => void",
      "description": "The row was tapped."
    },
    {
      "name": "enabled",
      "type": "boolean",
      "default": "true",
      "description": "A disabled row ignores taps."
    },
    {
      "name": "leadingIcon",
      "type": "ComposeIconName",
      "description": "A Material Symbols icon before the label."
    },
    {
      "name": "trailingIcon",
      "type": "ComposeIconName",
      "description": "A Material Symbols icon after the label."
    },
    {
      "name": "iconFilled",
      "type": "boolean",
      "default": "false",
      "description": "Uses the filled icon font."
    },
    {
      "name": "colors",
      "type": "ComposeDropdownMenuItemColors",
      "description": "Label and icon colors."
    }
  ]}
/>

<PropsTable
  title="DropdownMenuItemColors"
  source="composeTypes.ts#ComposeDropdownMenuItemColors"
  data={[
    {
      "name": "textColor",
      "type": "ColorValue",
      "description": "The label color."
    },
    {
      "name": "leadingIconColor",
      "type": "ColorValue",
      "description": "The leading icon color."
    },
    {
      "name": "trailingIconColor",
      "type": "ColorValue",
      "description": "The trailing icon color."
    },
    {
      "name": "disabledTextColor",
      "type": "ColorValue",
      "description": "The disabled label color."
    },
    {
      "name": "disabledLeadingIconColor",
      "type": "ColorValue",
      "description": "The disabled leading icon color."
    },
    {
      "name": "disabledTrailingIconColor",
      "type": "ColorValue",
      "description": "The disabled trailing icon color."
    }
  ]}
/>

<PropsTable
  title="ExposedDropdownMenuBox"
  source="composeTypes.ts#ComposeExposedDropdownMenuBoxProps"
  data={[
    {
      "name": "expanded",
      "required": true,
      "type": "boolean",
      "description": "The menu is open."
    },
    {
      "name": "onExpandedChange",
      "required": true,
      "type": "(expanded: boolean) => void",
      "description": "A tap, outside tap, or back press asked to expand or collapse."
    },
    {
      "name": "expandedRevision",
      "type": "number",
      "description": "Bump to force native expansion to expanded."
    },
    {
      "name": "value",
      "required": true,
      "type": "string",
      "description": "The read-only text in the field."
    },
    {
      "name": "placeholder",
      "type": "string",
      "description": "The hint shown when the value is empty."
    },
    {
      "name": "enabled",
      "type": "boolean",
      "default": "true",
      "description": "A disabled box ignores taps."
    }
  ]}
/>

## PullToRefreshBox

`PullToRefreshBox` wraps scrollable children with the Material 3 pull
gesture and indicator. A pull past the threshold calls `onRefresh`; the
parent keeps `isRefreshing` true until its reload finishes. Give the box a
bounded height so its list can scroll.

```tsx
import { useState } from 'react'
import { Android } from 'one/android'

function Feed({ items, reload }: { items: { id: string; title: string }[]; reload: () => Promise<void> }) {
  const [refreshing, setRefreshing] = useState(false)

  return (
    <Android.PullToRefreshBox
      isRefreshing={refreshing}
      onRefresh={() => void reload().finally(() => setRefreshing(false))}
      composeStyle={{ height: 320, fillMaxWidth: true }}
    >
      <Android.LazyColumn>
        {items.map((item) => (
          <Android.Text key={item.id} text={item.title} />
        ))}
      </Android.LazyColumn>
    </Android.PullToRefreshBox>
  )
}
```

<PropsTable
  title="PullToRefreshBox"
  source="composeTypes.ts#ComposePullToRefreshBoxProps"
  data={[
    {
      "name": "isRefreshing",
      "required": true,
      "type": "boolean",
      "description": "A reload is running; the indicator spins."
    },
    {
      "name": "onRefresh",
      "required": true,
      "type": "() => void",
      "description": "A pull past the threshold asked for a reload."
    },
    {
      "name": "enabled",
      "type": "boolean",
      "default": "true",
      "description": "A disabled box ignores pulls."
    }
  ]}
/>

## TooltipBox

`TooltipBox` shows a Material 3 tooltip on long-press over its children. A
`title` upgrades the plain tooltip to the rich form.

```tsx
import { Android } from 'one/android'

function SaveTip({ save }: { save: () => void }) {
  return (
    <Android.TooltipBox text="Save the file">
      <Android.IconButton onClick={save}>
        <Android.Icon name="save" />
      </Android.IconButton>
    </Android.TooltipBox>
  )
}
```

<PropsTable
  title="TooltipBox"
  source="composeTypes.ts#ComposeTooltipBoxProps"
  data={[
    {
      "name": "text",
      "required": true,
      "type": "string",
      "description": "The tooltip body."
    },
    {
      "name": "title",
      "type": "string",
      "description": "A title, which selects the rich tooltip."
    },
    {
      "name": "enabled",
      "type": "boolean",
      "default": "true",
      "description": "A disabled box ignores long-presses."
    }
  ]}
/>

## AnimatedVisibility

`AnimatedVisibility` fades and resizes its children in and out as `visible`
changes. `enter` and `exit` pick one transition each; unset, both use the
Material fade with a vertical resize.

```tsx
import { Android } from 'one/android'

function Reveal({ open }: { open: boolean }) {
  return (
    <Android.AnimatedVisibility visible={open} enter="expandVertically" exit="fade">
      <Android.Text text="Now you see me" />
    </Android.AnimatedVisibility>
  )
}
```

<PropsTable
  title="AnimatedVisibility"
  source="composeTypes.ts#ComposeAnimatedVisibilityProps"
  data={[
    {
      "name": "visible",
      "required": true,
      "type": "boolean",
      "description": "The children are shown."
    },
    {
      "name": "enter",
      "type": "ComposeAnimatedVisibilityTransition",
      "description": "fade, scale, slideVertically, or expandVertically."
    },
    {
      "name": "exit",
      "type": "ComposeAnimatedVisibilityTransition",
      "description": "fade, scale, slideVertically, or expandVertically. The slide and expand forms shrink on exit."
    }
  ]}
/>

## Material carousels

`HorizontalCenteredHeroCarousel` takes optional `maxItemWidth`,
`minSmallItemWidth`, and `maxSmallItemWidth`.
`HorizontalMultiBrowseCarousel` takes a required `preferredItemWidth` with
optional small widths. `HorizontalUncontainedCarousel` takes a required
`itemWidth`. Each direct Compose child is an item. All three take
`itemSpacing` (dp, zero by default), `contentPadding` (dp or
`{ start, top, end, bottom }`), `flingBehavior` (`singleAdvance` or
`noSnap`), and `userScrollEnabled` (default true). Hero and multi-browse
default to single-item snapping; uncontained defaults to free scrolling.
Widths must be positive, and spacing and padding must be nonnegative. Use a
finite height for the carousel.

```tsx
import { Android } from 'one/android'

function Gallery({ items }: { items: { id: string; title: string }[] }) {
  return (
    <Android.HorizontalUncontainedCarousel itemWidth={180} itemSpacing={8} style={{ height: 120 }}>
      {items.map((item) => (
        <Android.Box key={item.id} composeStyle={{ height: 120, fillMaxWidth: true }}>
          <Android.Text text={item.title} />
        </Android.Box>
      ))}
    </Android.HorizontalUncontainedCarousel>
  )
}
```

<PropsTable
  title="Carousel"
  source="composeTypes.ts#ComposeCarouselCommonProps"
  data={[
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "One item per direct Compose child."
    },
    {
      "name": "itemSpacing",
      "type": "number",
      "description": "The gap between items, in dp."
    },
    {
      "name": "contentPadding",
      "type": "number | ComposeLazyContentPadding",
      "description": "Inset around the items, in dp."
    },
    {
      "name": "flingBehavior",
      "type": "'singleAdvance' | 'noSnap'",
      "description": "Single-item snapping or free scrolling."
    },
    {
      "name": "userScrollEnabled",
      "type": "boolean",
      "description": "Whether swipes scroll the carousel."
    }
  ]}
/>

<PropsTable
  title="HeroCarousel"
  source="composeTypes.ts#ComposeHorizontalCenteredHeroCarouselProps"
  data={[
    {
      "name": "maxItemWidth",
      "type": "number",
      "description": "The widest a large item may be, in dp."
    },
    {
      "name": "minSmallItemWidth",
      "type": "number",
      "description": "The narrowest a small item may be, in dp."
    },
    {
      "name": "maxSmallItemWidth",
      "type": "number",
      "description": "The widest a small item may be, in dp."
    }
  ]}
/>

<PropsTable
  title="MultiBrowseCarousel"
  source="composeTypes.ts#ComposeHorizontalMultiBrowseCarouselProps"
  data={[
    {
      "name": "preferredItemWidth",
      "required": true,
      "type": "number",
      "description": "The item width, in dp."
    }
  ]}
/>

<PropsTable
  title="UncontainedCarousel"
  source="composeTypes.ts#ComposeHorizontalUncontainedCarouselProps"
  data={[
    {
      "name": "itemWidth",
      "required": true,
      "type": "number",
      "description": "The item width, in dp."
    }
  ]}
/>

## Floating toolbar

`HorizontalFloatingToolbar` lays out Compose children in a Material
toolbar. `variant` is `standard` (default) or `vibrant`. Put the optional
FAB content inside `HorizontalFloatingToolbar.FloatingActionButton`.

```tsx
import { Android } from 'one/android'

function EditBar({ edit, add }: { edit: () => void; add: () => void }) {
  return (
    <Android.HorizontalFloatingToolbar variant="vibrant">
      <Android.IconButton onClick={edit}>
        <Android.Icon name="edit" />
      </Android.IconButton>
      <Android.HorizontalFloatingToolbar.FloatingActionButton onPress={add}>
        <Android.Icon name="add" />
      </Android.HorizontalFloatingToolbar.FloatingActionButton>
    </Android.HorizontalFloatingToolbar>
  )
}
```

<PropsTable
  title="HorizontalFloatingToolbar"
  source="composeTypes.ts#ComposeHorizontalFloatingToolbarProps"
  data={[
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The toolbar content."
    },
    {
      "name": "variant",
      "type": "'standard' | 'vibrant'",
      "description": "The toolbar style."
    },
    {
      "name": "colors",
      "type": "Readonly<{ toolbarContainerColor?: ColorValue toolbarContentColor?: ColorValue fabContainerColor?: ColorValue fabContentColor?: ColorValue }>",
      "description": "Toolbar and FAB colors. Unset fields use the variant defaults."
    }
  ]}
/>

<PropsTable
  title="FloatingActionButton"
  source="composeTypes.ts#ComposeToolbarFabProps"
  data={[
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The FAB content."
    },
    {
      "name": "onPress",
      "type": "() => void",
      "description": "Runs when tapped."
    }
  ]}
/>

## Shapes

`Android.Shape` provides `Star`, `PillStar`, `Pill`, `Circle`,
`Rectangle`, `Polygon`, and `RoundedCorner`. Shapes are leaves; give them
explicit size through `style` at the root or `composeStyle` inside a tree.
`color` defaults to transparent. `cornerRounding`, `smoothing`,
`innerRadius`, and `radius` are fractions from zero to one, all defaulting
to zero; `verticesCount` is an integer of at least three (default six). Set
`radius={1}` for a full-size circle or star. Stars use the two radii;
polygons use the vertex count; Pill uses smoothing; Circle uses radius and
vertex count; Rectangle uses corner rounding and smoothing. RoundedCorner
uses `cornerRadii={{ topStart, topEnd, bottomStart, bottomEnd }}` in dp,
with omitted corners zero; logical corners follow layout direction.

```tsx
import { Android } from 'one/android'

function Badge() {
  return (
    <Android.Shape.Polygon color="#d24c30" verticesCount={5} cornerRounding={0.1} style={{ width: 80, height: 80 }} />
  )
}
```

<PropsTable
  title="Shape"
  source="composeTypes.ts#ComposeShapeProps"
  data={[
    {
      "name": "cornerRounding",
      "type": "number",
      "description": "Corner rounding, from 0 to 1."
    },
    {
      "name": "smoothing",
      "type": "number",
      "description": "Corner smoothing, from 0 to 1."
    },
    {
      "name": "verticesCount",
      "type": "number",
      "description": "Polygon vertices. An integer of at least three."
    },
    {
      "name": "innerRadius",
      "type": "number",
      "description": "The star inner radius, from 0 to 1."
    },
    {
      "name": "radius",
      "type": "number",
      "description": "The outer radius, from 0 to 1."
    },
    {
      "name": "cornerRadii",
      "type": "Readonly<{ topStart?: number topEnd?: number bottomStart?: number bottomEnd?: number }>",
      "description": "RoundedCorner radii in dp."
    },
    {
      "name": "color",
      "type": "ColorValue",
      "description": "The fill. Transparent when unset."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | Throws | Compose views | Throws |
| Controls | None | Native models | None |

## Limits and gotchas

- **Android only.** Every view throws outside an Android build; keep them in
  an Android branch or an `.android.tsx` file. `MaterialTheme` is the
  exception: elsewhere it renders its children, so a shared root can hold it.
- **Style at the root, composeStyle inside.** A nested node with `style`
  throws, as does a leaf with children.
- **Controlled values reset with a revision bump.** A new value alone loses
  to an unacknowledged native edit; increase `revision` in the same render.
- **Give scrollers bounds.** Lazy lists, carousels, and the refresh box
  need a bounded height or width to lay out.
