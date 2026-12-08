---
title: useLoaderState
---

`useLoaderState` is [`useLoader`](hooks-useLoader.md) plus a `refetch` function and a loading state.

## Usage

### With a loader

Pass the route's loader to get its data, `refetch` and `state`:

```tsx
import { useLoaderState, type LoaderProps } from 'one'

export async function loader({ path }: LoaderProps) {
  const query = new URL(path, 'http://localhost').searchParams.get('q') ?? ''
  return { query, results: await search(query) }
}

export default function SearchPage() {
  const { data, refetch, state } = useLoaderState(loader)

  return (
    <div>
      <h1>Results for {data.query}</h1>
      {state === 'loading' ? <Spinner /> : <Results data={data.results} />}
      <button onClick={refetch} disabled={state === 'loading'}>
        Refresh
      </button>
    </div>
  )
}
```

### Without a loader

Called with no argument, it returns only `refetch` and `state`, for any component inside the route, such as a refresh button:

```tsx
import { useLoaderState } from 'one'

function RefreshButton() {
  const { refetch, state } = useLoaderState()

  return (
    <button onClick={refetch} disabled={state === 'loading'}>
      {state === 'loading' ? 'Refreshing...' : 'Refresh'}
    </button>
  )
}
```

## Return value

| Property | Type | Description |
| --- | --- | --- |
| `data` | the loader's return type | The loader data, as `useLoader` returns it. Only when you pass a loader. |
| `refetch` | `() => Promise<void>` | Run the loader again for the current URL and replace the data. |
| `state` | `'idle' \| 'loading'` | `'loading'` while a refetch is in flight. |

Every component on the route reads the same data, so a refetch started anywhere updates all of them. If the loader redirects during a refetch, One follows the redirect. If it throws, `refetch` rejects and the hook throws the error to the nearest error boundary.

## Refetch after a mutation

```tsx
function CommentForm({ postId }) {
  const { refetch } = useLoaderState()

  async function handleSubmit(comment: string) {
    await submitComment(postId, comment)
    await refetch()
  }

  return <CommentEditor onSubmit={handleSubmit} />
}
```

## Polling

```tsx
function useLivePolling(intervalMs = 5000) {
  const { refetch, state } = useLoaderState()

  useEffect(() => {
    const interval = setInterval(() => {
      if (state === 'idle') refetch()
    }, intervalMs)

    return () => clearInterval(interval)
  }, [refetch, state, intervalMs])
}
```

## refetchLoader

Outside React, `refetchLoader(href)` from `one` reloads the loader data for any URL the app routes to:

```tsx
import { refetchLoader } from 'one'

await refetchLoader('/dashboard')
```

## Loader timing history

In development, `getLoaderTimingHistory()` from `one/devtools` returns the last 50 loader runs, newest first. It is empty in production.

```tsx
import { getLoaderTimingHistory } from 'one/devtools'

function DebugPanel() {
  const timings = getLoaderTimingHistory()

  return (
    <div>
      {timings.map((entry) => (
        <div key={`${entry.path}:${entry.startTime}`}>
          <strong>{entry.path}</strong>: {entry.totalTime}ms
          {entry.error && <span> (Error: {entry.error})</span>}
        </div>
      ))}
    </div>
  )
}
```

```ts
type LoaderTimingEntry = {
  path: string                      // route path, e.g. '/users/123'
  startTime: number                 // performance.now() when the load started
  moduleLoadTime?: number           // time to load the route module
  executionTime?: number            // time to run the loader
  totalTime?: number                // start to finish
  error?: string                    // error message if the loader failed
  source: 'preload' | 'initial' | 'refetch'  // what started the load
}
```

## Related

- [useLoader](hooks-useLoader.md): loader data only
- [useMatches](hooks-useMatches.md): loader data of every matched route
- [Loaders](routing-loader.md): writing route loaders
- [Layout loaders](routing-layouts.md#layout-loaders)
