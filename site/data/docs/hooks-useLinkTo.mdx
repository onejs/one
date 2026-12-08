---
title: "useLinkTo"
description: "Link props for a custom element that navigates like a Link."
---

`useLinkTo({ href, replace?, mask? })` returns `href`, `role` and `onClick` for a custom element that should navigate like a link, when `<Link asChild>` does not fit.

```tsx fileName=components/ProfileLink.tsx
import { useLinkTo } from 'one'
import * as UI from 'one/ui'

export function ProfileLink() {
  const linkProps = useLinkTo({ href: '/profile' })

  return (
    <UI.Button onClick={() => linkProps.onClick()}>
      Go to profile
    </UI.Button>
  )
}
```

## Signature

```ts
type LinkToProps = {
  href: string
  /** replace the current entry instead of pushing */
  replace?: boolean
  /** web: URL to show in the address bar */
  mask?: string
}

type LinkToResult = {
  /** the URL to show, for an anchor's href */
  href: string
  role: 'link'
  onClick: (event?: MouseEvent) => void
}
```

`onClick` pushes `href`, or replaces with `replace`. Spread the result onto an `<a>` on web and it behaves like `<Link>`: clicks with a modifier key, or on a link with a `target` or `download`, are left to the browser. Unlike `<Link>`, `href` is a plain string and is not checked against your routes.
