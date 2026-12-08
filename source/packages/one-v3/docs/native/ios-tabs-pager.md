---
title: iOS TabView and Pager
description: SwiftUI TabView, Tab, TabSection, tab slots, bottom accessory, and Pager under one/ios
---

<NativeHero
  src="/native/ios-tabs.webp"
  alt="one/ios TabView with a glass tab bar, a badge, a search tab, and a now playing accessory"
/>

`one/ios` tab navigation and swipe paging are SwiftUI's own. `TabView` is a
controlled tab view of `Tab` pages, with `TabSection` groups for the iPad
sidebar, `TabViewSlot` and `TabViewBottomAccessory` content around the bar, and
an optional `Toolbar`. `Pager` is a tab view without the bar: people swipe
between `Page` children.

Use `TabView` for top-level navigation with a bar, and `Pager` for swipe
flows with no chrome. In both, `selection` must name a mounted page, or
the view throws. Both are iOS only.

## Usage

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function FeedScreen() {
  return <span>Your feed.</span>
}

function Library({ openComposer }: { openComposer: () => void }) {
  const [tab, setTab] = useState('feed')

  return (
    <iOS.TabView selection={tab} onSelectionChange={setTab}>
      <iOS.Tab value="feed" titleKey="Feed" systemImage="house">
        <FeedScreen />
      </iOS.Tab>
      <iOS.Tab value="new" titleKey="New" systemImage="plus" onPress={openComposer} />
    </iOS.TabView>
  )
}
```

The first tab shows a page; the second is an action tab that runs its press
and never becomes the selection. `onReselect` reports a tap on the selected
tab.

## How it works

Selection is a controlled tab value with an event count and a revision. A
native tab change bumps the count and reports the new id; JavaScript calls the
change handler and acknowledges the event. Raising `revision` with a new
selection moves the tab view from the outside. Action tabs and section header
buttons run their callbacks directly instead of changing the selection.

On iOS 18 and later each page renders in the modern `Tab` API inside its own
navigation container, which stays transparent so the system bar shows the
content behind it; your page owns its background. Older iOS falls back to a
legacy `TabView`. Sections, tab modifiers, styles, and customization need iOS
18. Tab customization edits persist as JSON: pass `onCustomizationChange` to
bind it, persist the reported string, and pass it back as `customization`.

## TabView

`TabView` is a SwiftUI tab view. Only `Tab`, `TabSection`, `TabViewSlot`,
`TabViewBottomAccessory`, and one `Toolbar` may be its direct children.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function Home({ openComposer }: { openComposer: () => void }) {
  const [tab, setTab] = useState('feed')

  return (
    <iOS.TabView
      selection={tab}
      onSelectionChange={setTab}
      onReselect={(value) => console.log('reselected', value)}
    >
      <iOS.Tab value="feed" titleKey="Feed" systemImage="house">
        <span>Your feed.</span>
      </iOS.Tab>
      <iOS.Tab value="new" titleKey="New" systemImage="plus" onPress={openComposer} />
    </iOS.TabView>
  )
}
```

<PropsTable
  title="Props"
  source="types.ts#TabViewProps"
  data={[
    {
      "name": "selection",
      "required": true,
      "type": "string",
      "description": "The value of the selected page tab."
    },
    {
      "name": "onSelectionChange",
      "required": true,
      "type": "(value: string) => void",
      "description": "A native tab change, with the new value."
    },
    {
      "name": "onReselect",
      "type": "(value: string) => void",
      "description": "A tap on the selected tab outside a TabSection, with its value."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new selection to reset it from outside."
    },
    {
      "name": "tabViewStyle",
      "type": "TabViewStyle",
      "default": "\"automatic\"",
      "description": "automatic, sidebarAdaptable, tabBarOnly, or page."
    },
    {
      "name": "tabBarVisibility",
      "type": "Visibility",
      "default": "\"automatic\"",
      "description": "The tab bar on every page: automatic, visible, or hidden."
    },
    {
      "name": "customization",
      "type": "string",
      "default": "\"\"",
      "description": "Saved tab customization JSON, from onCustomizationChange."
    },
    {
      "name": "onCustomizationChange",
      "type": "(customization: string) => void",
      "description": "People reordered or hid tabs. Persist the JSON."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers on the tab view."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "Tab, TabSection, TabViewSlot, and TabViewBottomAccessory elements."
    }
  ]}
/>

## Tab

`Tab` is one tab. It takes either children, as a page, or `onPress`, as an
action tab, never both. Values must be unique and nonempty, and `systemImage`
and `image` are mutually exclusive.

```tsx
import { iOS } from 'one/ios'

function SearchTab() {
  return (
    <iOS.Tab value="search" titleKey="Search" systemImage="star" role="search" badge={3}>
      <span>Search results.</span>
    </iOS.Tab>
  )
}
```

<PropsTable
  title="Props"
  source="types.ts#TabProps"
  data={[
    {
      "name": "value",
      "required": true,
      "type": "string",
      "description": "Identifies the tab in selection."
    },
    {
      "name": "titleKey",
      "required": true,
      "type": "string",
      "description": "The tab label."
    },
    {
      "name": "systemImage",
      "type": "SFSymbolName | \"\"",
      "description": "An SF Symbol. Not with image."
    },
    {
      "name": "image",
      "type": "string",
      "description": "An asset catalog image. Not with systemImage."
    },
    {
      "name": "labelStyle",
      "type": "SDKLabelStyle",
      "description": "iconOnly keeps the title for VoiceOver only."
    },
    {
      "name": "navigationStack",
      "type": "boolean",
      "description": "Set false to skip the NavigationStack wrapper, so a nested NavigationSplitView renders."
    },
    {
      "name": "badge",
      "type": "string | number",
      "description": "A badge on the tab item."
    },
    {
      "name": "role",
      "type": "TabRole",
      "description": "search or prominent, the SwiftUI tab roles."
    },
    {
      "name": "tabPlacement",
      "type": "TabPlacement",
      "description": "automatic, pinned, or sidebarOnly."
    },
    {
      "name": "testID",
      "type": "string",
      "description": "Identifies the page in tests."
    },
    {
      "name": "onPress",
      "type": "() => void",
      "description": "Makes an action tab, which runs this and keeps the selection."
    },
    {
      "name": "swiftStyle",
      "type": "OneNativeStyle",
      "description": "SwiftUI modifiers on the page content."
    },
    {
      "name": "children",
      "type": "ReactNode",
      "description": "The page."
    }
  ]}
/>

`Tab` and `TabSection` share these SwiftUI tab modifiers:

<PropsTable
  title="Modifiers"
  source="types.ts#TabContentProps"
  data={[
    {
      "name": "disabled",
      "type": "boolean",
      "description": "Dims the tab. iOS 18.4 or later."
    },
    {
      "name": "hidden",
      "type": "boolean",
      "description": "Removes the tab from the bar and sidebar."
    },
    {
      "name": "customizationID",
      "type": "string",
      "description": "Lets people reorder or hide the tab."
    },
    {
      "name": "customizationBehavior",
      "type": "{ behavior: TabCustomizationBehavior for?: readonly AdaptableTabBarPlacement[] }",
      "description": "automatic, reorderable, or disabled, for the listed placements."
    },
    {
      "name": "defaultVisibility",
      "type": "{ visibility: Visibility for?: readonly AdaptableTabBarPlacement[] }",
      "description": "Shown or hidden until people customize, for the listed placements."
    },
    {
      "name": "springLoadingBehavior",
      "type": "SpringLoadingBehavior",
      "description": "Whether a drag hovering the tab opens it."
    },
    {
      "name": "accessibilityLabel",
      "type": "string",
      "description": "Read by VoiceOver in place of the title."
    },
    {
      "name": "accessibilityHint",
      "type": "string",
      "description": "What selecting the tab does."
    },
    {
      "name": "accessibilityValue",
      "type": "string",
      "description": "The tab's current value."
    },
    {
      "name": "accessibilityIdentifier",
      "type": "string",
      "description": "Identifies the tab item in UI tests."
    },
    {
      "name": "help",
      "type": "string",
      "description": "Help text for the tab. iOS 27 or later."
    }
  ]}
/>

## TabSection

`TabSection` groups tabs under a heading in the sidebar. Its children are
`Tab` elements, at least one.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function LibraryTabView() {
  const [tab, setTab] = useState('songs')

  return (
    <iOS.TabView tabViewStyle="sidebarAdaptable" selection={tab} onSelectionChange={setTab}>
      <iOS.TabSection id="music" title="Music">
        <iOS.Tab value="songs" titleKey="Songs" systemImage="star">
          <span>Your songs.</span>
        </iOS.Tab>
      </iOS.TabSection>
    </iOS.TabView>
  )
}
```

<PropsTable
  title="Props"
  source="types.ts#TabSectionProps"
  data={[
    {
      "name": "id",
      "required": true,
      "type": "string",
      "description": "Identifies the section."
    },
    {
      "name": "title",
      "required": true,
      "type": "string",
      "description": "The section heading."
    },
    {
      "name": "defaultSectionExpansion",
      "type": "TabSectionExpansion",
      "description": "automatic, expanded, or collapsed at first."
    },
    {
      "name": "sectionActions",
      "type": "readonly { id: string title: string systemImage?: SFSymbolName | \"\" onPress: () => void }[]",
      "description": "Buttons in the section header."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The tabs."
    }
  ]}
/>

## TabViewSlot

`TabViewSlot` fills a named tab view slot with ordinary content. Place it
directly inside `TabView`, alongside the `Tab` children. Each name may
appear once, the height must be above zero, and the slot keeps its
declared height and its content's event handlers as selection changes.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function PlayerTabView({ openPlayer }: { openPlayer: () => void }) {
  const [tab, setTab] = useState('home')

  return (
    <iOS.TabView selection={tab} onSelectionChange={setTab}>
      <iOS.Tab value="home" titleKey="Home" systemImage="house">
        <span>Home.</span>
      </iOS.Tab>
      <iOS.Tab value="other" titleKey="Other" systemImage="star">
        <span>Other.</span>
      </iOS.Tab>
      <iOS.TabViewSlot name="tabViewBottomAccessory" height={50}>
        <button type="button" onClick={openPlayer}>
          <span>Open player</span>
        </button>
      </iOS.TabViewSlot>
    </iOS.TabView>
  )
}
```

The bottom accessory remains above the system tab bar as selection changes.
The sidebar slots are `tabViewSidebarHeader`, `tabViewSidebarFooter`, and
`tabViewSidebarBottomBar`: they display only when the tab view presents a
sidebar and are absent from the compact iPhone tab bar. On iPad, use
`tabViewStyle="sidebarAdaptable"` to present the native sidebar; the header
and footer sit above the sidebar bottom bar, which spans the bottom of the
sidebar.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function SidebarTabView({ openSearch, openSettings, openProfile }: { openSearch: () => void; openSettings: () => void; openProfile: () => void }) {
  const [tab, setTab] = useState('home')

  return (
    <iOS.TabView tabViewStyle="sidebarAdaptable" selection={tab} onSelectionChange={setTab}>
      <iOS.Tab value="home" titleKey="Home" systemImage="house">
        <span>Home.</span>
      </iOS.Tab>
      <iOS.Tab value="other" titleKey="Other" systemImage="star">
        <span>Other.</span>
      </iOS.Tab>
      <iOS.TabViewSlot name="tabViewSidebarHeader" height={44}>
        <button type="button" onClick={openSearch}>
          <span>Search</span>
        </button>
      </iOS.TabViewSlot>
      <iOS.TabViewSlot name="tabViewSidebarFooter" height={48}>
        <button type="button" onClick={openSettings}>
          <span>Settings</span>
        </button>
      </iOS.TabViewSlot>
      <iOS.TabViewSlot name="tabViewSidebarBottomBar" height={52}>
        <button type="button" onClick={openProfile}>
          <span>Profile</span>
        </button>
      </iOS.TabViewSlot>
    </iOS.TabView>
  )
}
```

<PropsTable
  title="Props"
  source="types.ts#TabViewSlotProps"
  data={[
    {
      "name": "name",
      "required": true,
      "type": "TabViewSlotName",
      "description": "tabViewBottomAccessory (iOS 26), or a sidebar slot (iOS 18)."
    },
    {
      "name": "height",
      "required": true,
      "type": "number",
      "description": "The slot height in points. Must be above zero."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The slot content."
    }
  ]}
/>

## TabViewBottomAccessory

`TabViewBottomAccessory` sits above the tab bar, like a music player's now
playing bar. It needs iOS 26, and `TabView` takes one. It needs `children`,
`inline`, or `expanded`; a missing layout falls back to the others.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function PlayerBar() {
  const [tab, setTab] = useState('home')

  return (
    <iOS.TabView selection={tab} onSelectionChange={setTab}>
      <iOS.Tab value="home" titleKey="Home" systemImage="house">
        <span>Home.</span>
      </iOS.Tab>
      <iOS.TabViewBottomAccessory
        inline={<span>Evening Tide</span>}
        expanded={<span>Evening Tide, The Harbor Lights</span>}
      />
    </iOS.TabView>
  )
}
```

<PropsTable
  title="Props"
  source="types.ts#TabViewBottomAccessoryProps"
  data={[
    {
      "name": "isEnabled",
      "type": "boolean",
      "description": "Hides the accessory without remounting it. iOS 26.1 or later."
    },
    {
      "name": "children",
      "type": "ReactNode",
      "description": "Content for both layouts."
    },
    {
      "name": "inline",
      "type": "ReactNode",
      "description": "Content while the bar is minimized beside it."
    },
    {
      "name": "expanded",
      "type": "ReactNode",
      "description": "Content above the full bar."
    }
  ]}
/>

## Pager, Page

`Pager` is a tab view without the bar: people swipe between pages. Children
must be `Page` elements with unique nonempty ids, and `selection` must name a
mounted page. For a pager on both platforms, use
[UI.Pager](ui-pager.md).

Use `indexDisplayMode="always"` to show page indicators, `"never"` to hide them,
or `"automatic"` to let SwiftUI choose. The default is `"automatic"`.

```tsx
import { useState } from 'react'
import { iOS } from 'one/ios'

function Onboarding() {
  const [page, setPage] = useState('one')

  return (
    <iOS.Pager selection={page} onSelectionChange={setPage}>
      <iOS.Page id="one">
        <span>Welcome.</span>
      </iOS.Page>
      <iOS.Page id="two">
        <span>How it works.</span>
      </iOS.Page>
    </iOS.Pager>
  )
}
```

<PropsTable
  title="Pager"
  source="groupTypes.ts#PagerProps"
  data={[
    {
      "name": "selection",
      "required": true,
      "type": "string",
      "description": "The id of the shown page."
    },
    {
      "name": "indexDisplayMode",
      "type": "SDKPageTabViewStyleIndexDisplayModeValue",
      "default": "'automatic'",
      "description": "When SwiftUI shows page indicators: automatic, always, or never."
    },
    {
      "name": "onSelectionChange",
      "required": true,
      "type": "(id: string) => void",
      "description": "A swipe to another page."
    },
    {
      "name": "revision",
      "type": "number",
      "default": "0",
      "description": "Increase with a new selection to reset it from outside."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "Page elements."
    }
  ]}
/>

<PropsTable
  title="Page"
  source="groupTypes.ts#PageProps"
  data={[
    {
      "name": "id",
      "required": true,
      "type": "string",
      "description": "Identifies the page in selection."
    },
    {
      "name": "testID",
      "type": "string",
      "description": "Identifies the page in tests."
    },
    {
      "name": "children",
      "required": true,
      "type": "ReactNode",
      "description": "The page content."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | SwiftUI tabs | Throws | Throws |
| Sidebar | iPad sidebar | None | None |
| Paging | Swipe pages | None | None |

In One's headless native host, `TabView` draws the floating tab bar and honours
`swiftStyle={{ tabBarMinimizeBehavior }}`: the bar collapses as the page
scrolls down, and a tap on it expands it again. The `page` tab view style and
the iPad sidebar are not drawn there, so headless runs throw for them.

## Limits and gotchas

- **`tabBarMinimizeBehavior` follows the page's first scroll view.** One names a
  page's first `UI.Scroll` (or virtualized list) as the tab bar's content
  scroll view, so the bar minimizes as it scrolls with no extra wiring.
- **Selection must name a mounted page.** Both `TabView` and `Pager` throw
  otherwise, and an action tab never becomes the selection.
- **TabView takes markers only.** Anything but `Tab`, `TabSection`,
  `TabViewSlot`, `TabViewBottomAccessory`, and one `Toolbar` as direct
  children throws; markers rendered anywhere else throw too.
- **A tab is a page or an action.** Exactly one of children and `onPress`,
  and at most one of `systemImage` and `image`.
- **New chrome needs new iOS.** Sections, modifiers, styles, and
  customization need iOS 18; the bottom accessory needs iOS 26, its
  `isEnabled` iOS 26.1, and tab help text iOS 27.
