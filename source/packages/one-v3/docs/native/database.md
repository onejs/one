---
title: Database
description: SQLite on iOS and macOS, plus named key-value stores that also work on web
---

`one/database` opens SQLite databases on iOS and macOS. It ships inside
`one` as a native SQLite build, with synchronous queries for small reads and
an asynchronous connection that runs queries off the JavaScript thread. Use
it for local data you query: a message cache, an offline queue, a sync
store. Its methods match `bun:sqlite`, and in server code running on Bun
`one/database` is `bun:sqlite`'s `Database`. The default Android host has no
SQLite yet.

For a few named string values, `Database.openKeyValue` gives a small
store with the same API on every platform, web included. For one app-wide
store, see [Storage](storage.md); for secrets, see
[Secure Store](secure-store.md).

## Usage

```tsx
import { Database } from 'one/database'

const db = new Database('app.sqlite')
db.exec('CREATE TABLE IF NOT EXISTS notes (id INTEGER PRIMARY KEY, body TEXT NOT NULL)')

function addNote(body: string) {
  db.query('INSERT INTO notes (body) VALUES (?)').run(body)
}

function listNotes() {
  return db.query('SELECT id, body FROM notes ORDER BY id DESC').all()
}
```

Open once at module scope and reuse the connection. Pass values as `?`
parameters, which SQLite binds and escapes, never as text in the query.

## How it works

**Opening.** `new Database(path)` creates the file if it does not exist.
A relative path lives in the app's private storage folder, kept across
launches and updates; an absolute path is used as is; no path opens an
in-memory database.

**Statements.** `query(sql)` prepares a statement once and caches it by its
SQL text; `prepare(sql)` returns a fresh one. A statement's `all`, `get`,
`values` and `run` take the bound values as arguments, either positional or
as one object of named values.

**Threads.** The `Database` connection runs every query on the JavaScript
thread, which suits small reads during render. `await Database.openAsync(path)`
opens a second kind of connection whose methods return promises and run on
the connection's own thread, so long queries never block the UI. Its
statements add `iterateValues`, which streams rows in chunks, and `runBatch`,
which runs one statement for many sets of values.

**Key-value stores.** `openKeyValue({ name })` opens `one-kv-<name>.sqlite`
with one table of string keys and string values. Every call is synchronous:
`setItem` is an insert or update, `getItem` a lookup by primary key. Opening
the same name later reads what earlier connections wrote. On web each name is
a prefix in `localStorage` instead, with the same methods and the same
argument checks.

**Web and Android.** `new Database()` throws on web and in the default
Android host, which has no SQLite yet. `openKeyValue` works on both, with
the `localStorage` store described above.

## API reference

| Method | Returns | Does |
| --- | --- | --- |
| new Database(path?) | A connection | Opens or creates a file |
| Database.openAsync(path?) | A promise of an async connection | The same, off the JavaScript thread |
| Database.openKeyValue(options) | A key-value store | Takes a name |

The connection's methods:

| Method | Use it for |
| --- | --- |
| exec(sql) | Statements with no result, such as `CREATE TABLE` |
| query(sql) | A cached statement |
| prepare(sql) | A new statement |
| transaction(fn) | A function whose writes all land or all roll back |
| close() | Ending the connection |

A statement's methods: `all` returns every row as an object, `get` the first
row or `null`, `values` rows as arrays, `run` the `changes` and
`lastInsertRowid`, and `finalize` releases it.

<PropsTable
  title="Key-value store"
  source="database/keyValueValidate.ts#DatabaseKeyValue"
  data={[
    {
      "name": "getItem",
      "type": "(key: string) => string | null",
      "description": "The value, or null when the key is missing."
    },
    {
      "name": "setItem",
      "type": "(key: string, value: string) => void",
      "description": "Write or replace a value."
    },
    {
      "name": "removeItem",
      "type": "(key: string) => void",
      "description": "Delete one key."
    },
    {
      "name": "getAllKeys",
      "type": "() => string[]",
      "description": "Every key, sorted."
    },
    {
      "name": "clear",
      "type": "() => void",
      "description": "Delete every key in this store."
    },
    {
      "name": "close",
      "type": "() => void",
      "description": "End this connection. Later calls on it throw."
    }
  ]}
/>

## Platform differences

| | iOS and macOS | Android | Web |
| --- | --- | --- | --- |
| SQLite | Built in | Throws | Throws |
| Key-value store | One file per name | `localStorage` | `localStorage` |

## Limits and gotchas

- **Write in transactions.** A write outside `transaction` commits on its
  own, so a failure halfway leaves earlier rows written. Group related
  writes so they land together.
- **Sync queries block the UI.** The `Database` connection holds the JavaScript
  thread for the whole query. Keep it to reads you need during render and use
  `openAsync` for the rest.
- **Key-value values are strings.** `setItem` throws on anything else, so
  call `JSON.stringify` and `JSON.parse` for objects.
- **Names are checked.** Key-value store names are 1 to 128 letters, digits,
  dots, underscores, or hyphens, which keeps the file name safe; keys must be
  non-empty strings. Both throw otherwise.
- **A closed store stays closed.** Every call after `close` throws. Open the
  name again to get a new connection.
- **Web key-value data is per browser.** It lives in `localStorage`, so it
  shares that origin's quota and is lost when people clear site data.

## Examples

### Save several rows at once

```tsx
import { Database } from 'one/database'

const db = new Database('app.sqlite')
const insert = db.query('INSERT OR REPLACE INTO contacts (id, name) VALUES (?, ?)')

const saveContacts = db.transaction((contacts: { id: string; name: string }[]) => {
  for (const contact of contacts) insert.run(contact.id, contact.name)
})
```

Either every contact is saved or none is: an error inside the callback rolls
back the transaction.

### Remember a draft per screen

```tsx
import { useState } from 'react'
import { Database } from 'one/database'

const drafts = Database.openKeyValue({ name: 'drafts' })

function Composer({ threadId }: { threadId: string }) {
  const [text, setText] = useState(() => drafts.getItem(threadId) ?? '')
  return (
    <input
      value={text}
      onChange={(event) => {
        const next = event.target.value
        setText(next)
        drafts.setItem(threadId, next)
      }}
    />
  )
}
```

Reads are synchronous, so the saved draft is there on the first render with
no loading state, and the same code keeps drafts in `localStorage` on web.
