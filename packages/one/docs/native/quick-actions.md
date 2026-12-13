---
title: Quick Actions
description: Register Home Screen actions and receive their identifiers
---

`One.QuickActions` registers dynamic actions in the Home Screen menu
shown on a long press of your app icon. Each action has a unique id, a
title, and an optional subtitle. Selections arrive as plain identifier
strings, whether they cold-start the app or land while it runs.

On iOS items become `UIApplicationShortcutItem` entries. On web arguments
are still checked, but setting does nothing, reads come back empty, and
listeners never fire. On macOS `setItems` and `getItems` reject and
`addListener` throws. On Android items become launcher app shortcuts,
with the subtitle as the long label; how many show depends on the
launcher. Linux has no implementation: `One.QuickActions` is missing
there.

## Usage

```tsx
import { One } from 'one'

await One.QuickActions.setItems([
  { id: 'open-inbox', title: 'Inbox', subtitle: 'View recent messages' },
])

function openInbox() {}

function handleAction(id: string) {
  if (id === 'open-inbox') openInbox()
}

const remove = One.QuickActions.addListener(handleAction)

const initial = One.QuickActions.getInitialAction()
if (initial) handleAction(initial)
One.QuickActions.clearInitialAction()
```

`setItems` replaces the dynamic actions; an empty array removes them.
Handle both delivery paths: the listener for warm selections, the
initial action for cold starts.

## How it works

Static actions declared in the app's Info.plist are separate: iOS shows
those first and may leave fewer menu positions for dynamic items. The
system decides how many actions fit. The id delivered to JavaScript is
the action's native type string, including for a static action chosen
from the Home Screen.

`getInitialAction` returns the identifier that cold-started the current
process, or null. Reading it never clears it; call
`clearInitialAction` after handling it. If several cold actions arrive
before clearing, the latest wins. `addListener` receives selections
made while the process runs and returns a remover; it never replays the
initial action. Warm selections with no registered listener are
dropped, so register early, near the app root, when navigation must
respond while suspended. A selected dynamic action stays in the menu
after process death until a later `setItems` replaces or clears it.

Items need unique, non-empty string ids and titles, plus optional
string subtitles; bad input throws a `TypeError`. App
Intents and Siri shortcuts are separate APIs, not provided here.

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "setItems",
      "type": "(items: QuickActionItem[]) => Promise<void>",
      "description": "Replace the dynamic actions. Empty removes them."
    },
    {
      "name": "getItems",
      "type": "() => Promise<QuickActionItem[]>",
      "description": "The dynamic items registered right now."
    },
    {
      "name": "getInitialAction",
      "type": "() => string | null",
      "description": "The id that cold-started this process."
    },
    {
      "name": "clearInitialAction",
      "type": "() => void",
      "description": "Clear the cold-start id after handling."
    },
    {
      "name": "addListener",
      "type": "(listener: (id: string) => void) => () => void",
      "description": "Hear warm selections. Returns a remover."
    }
  ]}
/>

<PropsTable
  title="Item"
  source="specs/OneQuickActions.nitro.ts#QuickActionItem"
  data={[
    {
      "name": "id",
      "type": "string",
      "description": "Unique, non-empty. Delivered on selection."
    },
    {
      "name": "title",
      "type": "string",
      "description": "Shown in the menu."
    },
    {
      "name": "subtitle",
      "type": "string",
      "description": "Shown under the title. Optional."
    }
  ]}
/>

## Platform differences

| | iOS | Web | macOS |
| --- | --- | --- | --- |
| Items | `UIApplicationShortcutItem` | None | Rejects |
| `getInitialAction()` | The cold-start id | `null` | `null` |
| `addListener` | Warm selections | Never fires | Throws |

## Limits and gotchas

- **Handle both paths.** Cold starts arrive before listeners exist;
  warm taps need a listener. Missing either drops selections.
- **Clear after handling.** The initial id persists until cleared. A
  second cold start overwrites it, so clear promptly.
- **Static actions eat menu room.** Plist-declared actions show first
  on iOS. Keep the dynamic list short to stay visible.
- **Items outlive the process.** Menu items stay after the app quits. Refresh
  them on launch to match the signed-in state.

## Examples

### Route from the app root

```tsx
import { useEffect } from 'react'
import { One } from 'one'

function useQuickActionRoute(openInbox: () => void, openCompose: () => void) {
  useEffect(() => {
    function route(id: string) {
      if (id === 'open-inbox') openInbox()
      if (id === 'open-compose') openCompose()
    }
    const initial = One.QuickActions.getInitialAction()
    if (initial) route(initial)
    One.QuickActions.clearInitialAction()
    return One.QuickActions.addListener(route)
  }, [openInbox, openCompose])
}
```

Mounted near the root, the listener lives as long as the app. The initial
action is routed before the listener attaches, so a cold start opens the
right screen.

### Refresh actions on sign-in

```tsx
import { One } from 'one'

async function syncActions(signedIn: boolean) {
  if (!signedIn) {
    await One.QuickActions.setItems([])
    return
  }
  await One.QuickActions.setItems([
    { id: 'open-inbox', title: 'Inbox' },
    { id: 'open-compose', title: 'New message' },
  ])
}
```

Replacing the list on every auth change keeps signed-out users from
seeing signed-in shortcuts. The empty write clears the menu entirely.
