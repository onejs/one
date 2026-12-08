---
title: "Data and sync"
description: "Bring your own backend, one/data SQLite schemas and migrations, and plug in any sync engine."
---

One ships no required database, ORM or auth provider. Use loaders and HTTP endpoints against any backend, typed SQLite schemas from `one/data`, or a local-first sync engine you plug in.

| Pattern | Packages | When to use it |
| --- | --- | --- |
| Bring your own backend | `one` (`loader`, `+api.ts`, `one/database`) | You already use Postgres, Drizzle, Prisma, Supabase, REST, GraphQL, or TanStack Query. |
| Standalone SQLite schemas | `one/data` | You want typed SQLite tables and migrations (`one data`) with no other dependency. |
| Local-first sync | your sync engine, with `one/database` storage | You want real-time multi-device sync and offline mutations. See [Plugging in a sync engine](#plugging-in-a-sync-engine). |

## Bring your own backend

Read server data in a `loader` or an `+api.ts` endpoint (see [Routing](routing.md)): query any database or SDK there and return serializable results to your components:

```ts server/projects.ts
export type Project = { id: string; name: string }

export async function listProjects(): Promise<Project[]> {
  // query any database or SDK here: Drizzle, Prisma, pg, Supabase
  return [{ id: '1', name: 'First project' }]
}
```

```tsx routes/projects+ssr.tsx
import { useLoader } from 'one'
import { listProjects } from '../server/projects'

export async function loader() {
  return { projects: await listProjects() }
}

export default function ProjectsPage() {
  const { projects } = useLoader(loader)
  return (
    <ul>
      {projects.map((p) => (
        <li key={p.id}>{p.name}</li>
      ))}
    </ul>
  )
}
```

For mutations, form posts, webhooks and calls that return a value, export `POST`, `PATCH` or `DELETE` handlers from `+api.ts` routes. On the device, open a SQLite database with `one/database`, or keep small settings in `One.Storage` and secrets in `One.SecureStore`.

## Standalone SQLite schemas

`one/data` is part of `one` and has no other dependencies. It defines typed SQLite tables, columns, indexes, relationships and migrations, which run against `bun:sqlite`, Cloudflare Durable Objects or `one/database`.

```ts data/schema.ts
import { createSchema, integer, relationships, string, table, timestamp } from 'one/data'

export const note = table('note')
  .private()
  .columns({
    id: string(),
    title: string(),
    body: string().default(''),
    updatedAt: timestamp(),
  })
  .primaryKey('id')
  .index('note_updated_idx', ['updatedAt'])

export const draft = table('draft')
  .local({ persistence: 'device' })
  .columns({
    id: string(),
    noteId: string().optional(),
    body: string(),
    updatedAt: integer(),
  })
  .primaryKey('id')

export const draftAttachment = table('draft_attachment')
  .local({ persistence: 'device' })
  .columns({
    id: string(),
    draftId: string(),
    path: string(),
  })
  .primaryKey('id')

export const schema = createSchema({
  tables: [note, draft, draftAttachment],
  relationships: [
    relationships(draft, ({ many }) => ({
      attachments: many({
        sourceField: ['id'],
        destField: ['draftId'],
        destSchema: draftAttachment,
      }),
    })),
  ],
})
```

Each table declares its scope. One records the scope in the schema and checks relationships against it; the server or sync engine that reads the schema decides who may read each table.

- **`.private()`** (default): a server table for signed-in or authorized reads.
- **`.public()`**: a server table anyone may read.
- **`.local({ persistence: 'device' | 'memory' })`**: a table that stays on the client and never syncs. `'device'` (the default) survives restarts; `'memory'` lasts for the session.

Relationships stay inside a scope: server tables relate only to server tables and local tables only to local tables, and a public table cannot relate to a private one. A `'device'` table cannot have a foreign key to a `'memory'` table.

Generate and apply SQL migrations with `one data`, or call `migrate()` and `converge()` from `one/data`:

```sh
one data generate add_notes   # diff the schema and write a SQL migration
one data custom backfill --ts # start a SQL and TypeScript data migration
one data migrate --seed       # apply pending migrations, then seed.ts
one data push                 # bring the local database to the schema without a migration
one data status               # list applied and pending migrations
```

## Plugging in a sync engine

One has no sync service of its own. A local-first or real-time sync engine plugs in at three places:

| Integration point | Where to wire it |
| --- | --- |
| Build | Add the engine's Bun plugin, if it has one, to `bun.plugins` in `one.config.ts`. It runs for web and native builds. |
| Provider | Mount the engine's client or provider in the root `_layout.tsx` so every route shares one instance. |
| Storage | Keep its device cache in `one/database` or `Database.openKeyValue()`, and its tokens in `One.SecureStore`. |

Server pieces (auth checks, mutations, webhooks) go in `+api.ts` endpoints and `_middleware.ts`, which run on every deploy target.

## Mixing backends cleanly

Each kind of data has a natural home:

| Data | Home |
| --- | --- |
| Synced rows (lists, items, metadata) | Your sync engine. |
| Device-only drafts, cursors, and preferences | `one/database` or `openKeyValue()`, so they work offline and never reach the server. |
| Ephemeral UI state (active filters, selections) | React state. |
| Large payloads, third-party APIs, webhooks | Loaders and `+api.ts` endpoints. |
