---
title: useFocusEffect
---

`useFocusEffect(effect, deps?)` is `useEffect` that runs only while the screen is focused. The effect runs when the screen gains focus, and its cleanup runs when the screen loses focus.

It takes a dependency array directly, so the callback does not need `useCallback`.

## Usage

```tsx
import { useFocusEffect } from 'one'

function Profile({ userId }) {
  const [user, setUser] = useState(null)

  useFocusEffect(
    () => {
      const unsubscribe = API.subscribe(userId, (user) => setUser(user))
      return () => unsubscribe()
    },
    [userId]
  )

  return <ProfileContent user={user} />
}
```

## Parameters

| Parameter | Type | Description |
| --- | --- | --- |
| `effect` | `() => void \| (() => void)` | The effect. It may return a cleanup function. |
| `deps` | `unknown[]` | Re-run the effect when one of these changes. Defaults to `[]`. |

## Behavior

- **Focus**: the effect runs.
- **Blur and unmount**: the cleanup runs.
- **Dependency change while focused**: the cleanup runs, then the effect. While the screen is not focused, a change waits until it is focused again.

The effect always sees the latest props and state, even when they are not in `deps`.
