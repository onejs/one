---
title: "Local-first data"
description: "Combine one/database SQLite, cross-platform key-value stores, route loaders, API routes and your own sync engine for fast offline-capable One apps."
---

One ships no required database or backend. It gives you local storage (`one/database`, `One.Storage`, `One.SecureStore`), server routes (`loader` exports and `+api.ts` endpoints), and room for any sync engine.

## Pick the right storage layer

| Need | Tool | Platforms |
| --- | --- | --- |
| Full relational queries, message caches, offline queues | `new Database()` | iOS, macOS, Android |
| Fast synchronous per-feature drafts or caches | `Database.openKeyValue()` | iOS, macOS, Android, Web |
| Simple app-wide settings and flags | `One.Storage` | All platforms |
| Session tokens, API keys, refresh tokens | `One.SecureStore` | iOS, macOS, Android |
| Secrets that need biometrics or the passcode to read | `One.ProtectedStore` | iOS, macOS |
| Multi-device real-time sync and permissions | Your sync engine ([plugging one in](data.md#plugging-in-a-sync-engine)) | All platforms |
| Server-fetched page data and mutations | Route `loader` + `+api.ts` | Web and native (via `ONE_SERVER_URL`) |

## Local SQLite on mobile

Open the SQLite file once at module scope and reuse the connection. Its queries run on the JavaScript thread, so keep them to the small reads the first render needs, and use `Database.openAsync` for larger work. See [Database](native/database.md).

```ts fileName=lib/notesDb.ios.ts
import { Database } from 'one/database'

const db = new Database('notes.sqlite')

db.exec(`
  CREATE TABLE IF NOT EXISTS notes (
    id TEXT PRIMARY KEY,
    body TEXT NOT NULL,
    updated_at INTEGER NOT NULL,
    pending_sync INTEGER NOT NULL DEFAULT 1
  )
`)

const save = db.query(
  'INSERT OR REPLACE INTO notes (id, body, updated_at, pending_sync) VALUES (?, ?, ?, ?)',
)

export function saveNoteLocally(id: string, body: string) {
  save.run(id, body, Date.now(), 1)
}

export function listLocalNotes() {
  return db.query('SELECT id, body, updated_at FROM notes ORDER BY updated_at DESC').all()
}

export const upsertBatch = db.transaction(
  (items: { id: string; body: string; updatedAt: number }[]) => {
    for (const item of items) save.run(item.id, item.body, item.updatedAt, 0)
  },
)
```

Pass values as `?` parameters, never interpolated into SQL, and wrap multi-row updates in `db.transaction` so a failure halfway rolls back.

## Instant drafts across web and native

For the same synchronous store on web and native, such as unsent drafts per thread, use `Database.openKeyValue`. On native it writes one SQLite file per store name; on the web it uses `localStorage`, with the same API and validation:

```tsx fileName=components/DraftInput.tsx
import { Database } from 'one/database'
import { useState } from 'react'

const drafts = Database.openKeyValue({ name: 'composer-drafts' })

export function DraftInput({ threadId }: { threadId: string }) {
  const [text, setText] = useState(() => drafts.getItem(threadId) ?? '')

  return (
    <input
      value={text}
      onChange={(event) => {
        const next = event.target.value
        setText(next)
        if (next) drafts.setItem(threadId, next)
        else drafts.removeItem(threadId)
      }}
    />
  )
}
```

The store lives on the device. A web prerender has no `localStorage`, so `Database.openKeyValue` refuses to open there and stops `one build` on an `ssg` or `ssr` route. Render the routes that use it on the client with a `+spa` suffix:

```tsx fileName=routes/drafts+spa.tsx
import { DraftInput } from '../components/DraftInput'

export default function Drafts() {
  return <DraftInput threadId="welcome" />
}
```

## Syncing with `+api.ts` endpoints from native and web

On the web, `fetch('/api/notes')` resolves against the page's origin. Native apps have no page origin, so prefix requests with `process.env.ONE_SERVER_URL`:

```ts fileName=lib/syncNotes.ts
const API_BASE = process.env.ONE_SERVER_URL ?? ''

export async function pushNoteToServer(note: { id: string; body: string }) {
  const response = await fetch(`${API_BASE}/api/notes`, {
    method: 'POST',
    headers: { 'content-type': 'application/json' },
    body: JSON.stringify(note),
  })
  if (!response.ok) {
    throw new Error(`Sync failed: ${response.status}`)
  }
  return response.json()
}
```

Pair this with a matching `+api.ts` route on the server:

```ts fileName=routes/api/notes+api.ts
export async function POST(request: Request) {
  const payload = (await request.json()) as { id?: string; body?: string }
  if (!payload.id || typeof payload.body !== 'string') {
    return Response.json({ error: 'Invalid note' }, { status: 400 })
  }
  await persistNote(payload.id, payload.body)
  return Response.json({ ok: true })
}
```

`one dev` sets `ONE_SERVER_URL`. For production native builds, set it in the build environment.

## Multi-device sync

For reactive queries, permissions the server enforces, optimistic writes and conflict resolution across web, iOS and Android, use a sync engine instead of your own protocol. See [Plugging in a sync engine](data.md#plugging-in-a-sync-engine). Keep `one/database` for local caches, search indexes and offline queues, and `loader` exports for pages search engines must see.

## Related

- [Database API](native/database.md)
- [Storage API](native/storage.md)
- [SecureStore API](native/secure-store.md)
- [API routes](routing-api-routes.md)
- [Loaders](routing-loader.md)
