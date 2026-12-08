---
title: "setServerData / getServerData"
description: "Pass small JSON-serializable values from server rendering to the browser."
---

<Status is="developing" />

`setServerData(key, value)` stores a JSON-serializable value while the server renders a page and embeds it in the HTML. `getServerData(key)` reads it synchronously in the browser, for example during hydration, and returns `undefined` for a key that was never set.

```tsx fileName=lib/serverCache.ts
import { getServerData, setServerData } from 'one'

export async function fetchOnce(url: string) {
  if (typeof window === 'undefined') {
    const data = await fetch(url).then((res) => res.json())
    setServerData(url, data)
    return data
  }

  return getServerData(url) ?? (await fetch(url).then((res) => res.json()))
}
```

A route `loader` can call `setServerData` too:

```ts fileName=routes/items/[id]+ssr.tsx
import { setServerData, type LoaderProps } from 'one'

export async function loader({ params }: LoaderProps<{ id: string }>) {
  setServerData('itemId', params.id)
  return { id: params.id }
}
```

Only the HTML document carries the data. A loader that runs for client-side navigation can call `setServerData`, but the value reaches no client.

In the browser `setServerData` throws, and on the server `getServerData` throws; `setServerData` also throws outside a request. On native, `setServerData` does nothing and `getServerData` returns `undefined`. For route data, return it from `loader` and read it with `useLoader(loader)`.
