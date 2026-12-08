---
title: useBlocker
---

`useBlocker(shouldBlock)` holds a navigation away from the current screen until the user confirms it, for example to protect unsaved form changes.

## Usage

```tsx
import { useBlocker } from 'one'
import { useState } from 'react'

export default function EditPage() {
  const [isDirty, setIsDirty] = useState(false)
  const blocker = useBlocker(isDirty)

  return (
    <>
      <form onChange={() => setIsDirty(true)}>
        <input type="text" />
        <button type="submit">Save</button>
      </form>

      {blocker.state === 'blocked' && (
        <div className="modal">
          <p>You have unsaved changes. Leave anyway?</p>
          <button onClick={blocker.reset}>Stay</button>
          <button onClick={blocker.proceed}>Leave</button>
        </div>
      )}
    </>
  )
}
```

## Blocking with a function

On web, pass a function to decide per navigation:

```tsx
const blocker = useBlocker(({ currentLocation, nextLocation }) => {
  // Only block when leaving the /edit section
  return currentLocation.startsWith('/edit') && !nextLocation.startsWith('/edit')
})
```

It receives:

- `currentLocation`: the current path with its query
- `nextLocation`: where the navigation is going
- `historyAction`: `'push'`, `'pop'` (back or forward) or `'replace'`

On native, the function runs while rendering, with `nextLocation: 'previous screen'` and `historyAction: 'pop'`; if it returns `true`, every removal of the screen is blocked.

## Blocker states

### `'unblocked'`

Nothing is held.

```tsx
if (blocker.state === 'unblocked') {
  // navigation is allowed
}
```

### `'blocked'`

A navigation is held, waiting for the user.

```tsx
if (blocker.state === 'blocked') {
  blocker.location  // where the navigation was going
  blocker.reset()   // cancel it and stay
  blocker.proceed() // let it continue
}
```

### `'proceeding'`

The user chose to continue and the navigation is running. The state returns to `'unblocked'` when it finishes.

```tsx
if (blocker.state === 'proceeding') {
  blocker.location  // where the navigation is going
}
```

## Platform behavior

### Web

On web, `useBlocker` holds:

- **Router navigation**: `Link`, `router.push`, `replace`, `back` and the rest
- **Back and forward buttons**: One undoes the history move and replays it if you call `proceed()`
- **Closing or reloading the tab**: through `beforeunload`, which shows the browser's own prompt

It does not see a full page load started outside the router, such as setting `window.location`.

### Native

On native, `useBlocker` holds the removal of its screen:

- **Back**: the back button, the swipe-back gesture, the Android back button, and `router.back()` or `dismiss()`
- **Other removals**: any navigation that would remove the screen from its stack

Navigating forward from the screen is not held. Nothing can stop the app from being closed or backgrounded, and `blocker.location` is `'previous screen'` for a back navigation.

## Types

```tsx
import type { Blocker, BlockerFunction, BlockerState } from 'one'

// BlockerState is 'unblocked' | 'blocked' | 'proceeding'

// BlockerFunction signature
type BlockerFunction = (args: {
  currentLocation: string
  nextLocation: string
  historyAction: 'push' | 'pop' | 'replace'
}) => boolean
```

## Example: form with a confirmation dialog

```tsx
import { useBlocker } from 'one'
import { useState } from 'react'

export default function EditProfile() {
  const [formData, setFormData] = useState({ name: '', email: '' })
  const [savedData, setSavedData] = useState({ name: '', email: '' })

  // Check if form has unsaved changes
  const hasUnsavedChanges =
    formData.name !== savedData.name ||
    formData.email !== savedData.email

  const blocker = useBlocker(hasUnsavedChanges)

  const handleSave = () => {
    // Save logic here...
    setSavedData(formData)
  }

  return (
    <div>
      <h1>Edit Profile</h1>

      <input
        value={formData.name}
        onChange={(e) => setFormData(prev => ({ ...prev, name: e.target.value }))}
        placeholder="Name"
      />

      <input
        value={formData.email}
        onChange={(e) => setFormData(prev => ({ ...prev, email: e.target.value }))}
        placeholder="Email"
      />

      <button onClick={handleSave}>Save Changes</button>

      {blocker.state === 'blocked' && (
        <div className="dialog-overlay">
          <div className="dialog">
            <h2>Unsaved Changes</h2>
            <p>You have unsaved changes that will be lost.</p>
            <div className="dialog-actions">
              <button onClick={blocker.reset}>
                Keep Editing
              </button>
              <button onClick={blocker.proceed}>
                Discard Changes
              </button>
            </div>
          </div>
        </div>
      )}
    </div>
  )
}
```

Clear the blocking condition when the user saves, as `setSavedData` does above, so the next navigation is not held.
