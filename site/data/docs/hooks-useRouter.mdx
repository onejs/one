---
title: useRouter
---

`useRouter()` returns the router's navigation functions. The object is stable: it does not change on navigation, so reading it never re-renders your component. Outside React, import `router` from `one`; it has the same functions.

```tsx
type Router = {
  /** Push a new entry. */
  push: (href: Target, options?: NavigationOptions) => Promise<void>
  /** Go back to href if it is earlier in the history, otherwise push it. Does nothing if href is the current URL. */
  navigate: (href: Target, options?: NavigationOptions) => Promise<void>
  /** Replace the current entry. */
  replace: (href: Target, options?: NavigationOptions) => Promise<void>
  /** Go back one entry. */
  back: () => void
  /** Whether there is an entry to go back to. */
  canGoBack: () => boolean
  /** Go back `count` entries (default 1). */
  dismiss: (count?: number) => void
  /** Go back to the first entry. */
  dismissAll: () => void
  /** Same as canGoBack. */
  canDismiss: () => boolean
  /** Drop every history entry except the current one. */
  clearHistory: () => void
  /** Merge into the current URL's query, replacing the entry. null or undefined removes a key. */
  setParams: (params?: Record<string, SearchValue | SearchValue[] | null | undefined>) => Promise<void>
  /** Called on every navigation state change. Returns an unsubscribe function. */
  subscribe: (listener: (state: NavigatorState) => void) => () => void
  /** Called with 'loading' when a navigation starts loading and 'loaded' when it settles. */
  onLoadState: (listener: (state: 'loading' | 'loaded') => void) => () => void
}

type Target = string | { pathname: string; params?: Record<string, unknown> }

type NavigationOptions = {
  /** false keeps the scroll position (web) */
  scroll?: boolean
  /** share a scroll position with routes under this path (web) */
  scrollGroup?: string
  /** show a different URL in the address bar (web); unmaskOnReload loads the shown URL on reload */
  mask?: { href: Target; unmaskOnReload?: boolean }
}
```

`SearchValue` is `string | number | boolean`. `push`, `navigate` and `replace` resolve when the navigation settles, after the destination has loaded.

Unlike `<Link href>`, the `href` arguments here are not checked against your routes.

## Route masking

On web, `mask` shows a different URL in the address bar than the route you navigate to, for example a modal route that should read as the item's page:

```tsx
const router = useRouter()

// renders /photos/5/modal, shows /photos/5
router.push('/photos/5/modal', {
  mask: { href: '/photos/5' },
})
```

Back and forward restore the real route of each entry.

## Related

### useNavigationContainerRef

Returns a ref-like object for code written against a navigation container: `current` is `null` until the app's root mounts, and it has `isReady()`, `getRootState()`, `canGoBack()`, `goBack()` and `dispatch(action)`.

```tsx
import { useNavigationContainerRef } from 'one'

function Component() {
  const navigationContainerRef = useNavigationContainerRef()

  if (navigationContainerRef.current) {
    const state = navigationContainerRef.current.getRootState()
  }
}
```

Use `useRouter()` for anything else.

### useUnstableGlobalHref

Returns the current URL path with its query, such as `'/docs/routing?tab=settings'`.

```tsx
import { useUnstableGlobalHref } from 'one'

function Component() {
  const href = useUnstableGlobalHref()
}
```

<Notice type="warning">
This hook is unstable and may change. Prefer `usePathname()` and `useSearchParams()`.
</Notice>
