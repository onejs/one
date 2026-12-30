---
title: File System
description: Read, write, and organize files in the app's own folders on iOS, Android, and web
---

`One.FileSystem` reads and writes files in the app's private folders:
documents, caches, application support, and a temporary folder. On iOS it
uses `FileManager`, on Android `java.io.File` under the app's data folder,
and on web the browser's Origin Private File System.

It has two layers. Flat promise functions such as `writeFile` and
`readDirectory` cover everyday work and behave the same on every platform.
The `File`, `Directory`, and `Paths` classes add typed reads, synchronous
calls, hashes, random-access handles, and streams. On web only their async
methods work.

## Usage

```tsx
import { One } from 'one'

const { File, Directory, Paths } = One.FileSystem

async function saveDraft(id: string, body: string) {
  const drafts = new Directory(Paths.document, 'drafts')
  if (!drafts.exists) drafts.create()
  await new File(drafts, `${id}.txt`).write(body)
}

async function readDraft(id: string) {
  const file = new File(Paths.document, 'drafts', `${id}.txt`)
  return file.exists ? file.text() : null
}
```

A `File` or `Directory` is only a location until you act on it;
constructing one never touches the disk.

## How it works

**Locations.** Paths are absolute `file://` URIs. `getDirectories()`
returns the four app folders synchronously, each ending in `/`. On Android
they are a `Documents` folder inside the app's files folder, the cache
folder, the files folder, and a `tmp` folder inside the cache. Join names
onto them with the class constructors or `new URL(name, folder)`.
`Paths.bundle` is the app bundle on iOS and the APK's assets on Android,
as read-only `asset://` URIs.

**Threads.** Async calls run on one serial background queue per app: a
dispatch queue on iOS and a single-thread executor on Android. Because the
queue is serial, calls you await in order see each other's results. Sync
calls, such as `textSync`, `writeSync`, `list`, and `create`, run on the
JavaScript thread and block it until the disk answers.

**Protected roots.** The app's home, Documents, Library, Caches, Application
Support, and temporary folders cannot be moved or deleted; trying rejects
with `E_FILE_PERMISSION`. Their contents can.

**Reading bytes.** Besides `text()`, `bytes()`, and `base64()`, One's
`fetch` on iOS and Android reads `file://` URIs, including files that the
document and image pickers return.

**Web.** Files live in the Origin Private File System, private to the site
and hidden from the user. URIs look like `opfs://one/documents/`. Every
operation runs in order, and a write resolves only once its stream closes.
Only the classes' async methods work there. Sync methods, property reads
such as `exists` and `size`, `create`, `delete`, `rename`, `list` and
`Paths.bundle` throw. Use the flat functions to create, list and delete.

For WebKit tests, use a persistent browser profile. In an ephemeral session,
`navigator.storage.getDirectory()` can reject before One can open a file.

## API reference

**Flat functions**

| Function | Result |
| --- | --- |
| getDirectories() | The four folders, returned synchronously |
| getInfo(uri) | What is at the URI |
| readDirectory(uri) | The entries in a folder |
| makeDirectory(uri, intermediates?) | Once created |
| writeFile(uri, contents, encoding?) | Once written |
| copy(from, to), move(from, to) | Once done |
| delete(uri) | Once removed, recursively |

<PropsTable
  title="FileInfo"
  source="file-system/contracts.ts#FileInfo"
  data={[
    {
      "name": "uri",
      "type": "string",
      "description": "The URI asked about."
    },
    {
      "name": "exists",
      "type": "boolean",
      "description": "Whether anything is there."
    },
    {
      "name": "isDirectory",
      "type": "boolean",
      "description": "Whether it is a folder."
    },
    {
      "name": "size",
      "type": "number",
      "description": "Size in bytes, when something exists there."
    },
    {
      "name": "modifiedAt",
      "type": "number",
      "description": "Last change in Unix milliseconds, when something exists there."
    }
  ]}
/>

<PropsTable
  title="FileEntry"
  source="file-system/contracts.ts#FileEntry"
  data={[
    {
      "name": "name",
      "type": "string",
      "description": "The file or folder name."
    },
    {
      "name": "uri",
      "type": "string",
      "description": "Its full URI."
    },
    {
      "name": "isDirectory",
      "type": "boolean",
      "description": "Whether it is a folder."
    }
  ]}
/>

**File**

| Member | Does |
| --- | --- |
| uri, name, extension, parentDirectory | Read the location |
| exists, size, type | Read live metadata |
| creationTime, lastModified | Times, or null |
| info() | Existence, size and times at once |
| text, bytes, base64 | Read, with Sync twins |
| arrayBuffer, json | Read as a buffer or JSON |
| write(content, options?) | Write, with a Sync twin |
| digest(algorithm) | A lowercase hex hash |
| create, delete, rename | Change it, synchronously |
| copy, move | Relocate, with Sync twins |
| open(mode?) | A FileHandle |
| readableStream, writableStream | Streams of bytes |

**Directory**

| Member | Does |
| --- | --- |
| uri, name, parentDirectory | Read the location |
| exists, size | Read live metadata |
| info() | Existence, size, times and child names |
| list() | Sorted File and Directory children |
| create(options?) | Create it |
| createFile, createDirectory | Create and return a child |
| delete, rename | Change it |
| copy, move | Relocate, with Sync twins |

**Paths** has `document`, `cache`, and `bundle` folders, `totalDiskSpace`
and `availableDiskSpace` in bytes, `info(...uris)`, and string helpers that
take files, folders, or strings: `join`, `dirname`, `basename`, `extname`,
`normalize`, `parse`, `relative`, and `isAbsolute`.

<PropsTable
  title="FileWriteOptions"
  source="file-system/types.ts#FileWriteOptions"
  data={[
    {
      "name": "encoding",
      "type": "FileEncoding",
      "default": "\"utf8\"",
      "description": "utf8 or base64, for string content."
    },
    {
      "name": "append",
      "type": "boolean",
      "default": "false",
      "description": "Add to the end instead of replacing."
    }
  ]}
/>

<PropsTable
  title="DirectoryCreateOptions"
  source="file-system/types.ts#DirectoryCreateOptions"
  data={[
    {
      "name": "intermediates",
      "type": "boolean",
      "description": "Create missing parent folders."
    },
    {
      "name": "overwrite",
      "type": "boolean",
      "description": "Replace what is already there."
    },
    {
      "name": "idempotent",
      "type": "boolean",
      "description": "Succeed if the folder exists."
    }
  ]}
/>

`FileMode` is `ReadWrite` (the default), `ReadOnly`, `WriteOnly`, `Append`,
or `Truncate`; write-only modes create a missing file. `digest` takes
`'MD5'`, `'SHA-1'`, `'SHA-256'`, `'SHA-384'`, or `'SHA-512'`.

A missing file throws `One.FileSystem.NotFoundError`, a taken destination
`One.FileSystem.ExistsError`, and a read-only place
`One.FileSystem.PermissionError`. Other failures on iOS and Android are a
`One.Error` with the `code` `E_FILE_URI`, `E_FILE_ENCODING` or `E_FILE_FAILED`.

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Storage | App sandbox | App data folder | Private browser storage |
| Flat functions | Yes | Yes | Yes |
| Class sync members and properties | Yes | Yes | Throw |
| App bundle | Read-only | Read-only APK assets | Throws |
| MD5 digest | Yes | Yes | Rejects |

## Limits and gotchas

- **Parents must exist for writes.** `writeFile` and `write` fail when the
  folder is missing. Create it first; `makeDirectory` creates parents by
  default, and the class `create` takes `intermediates`.
- **Copy and move do not overwrite by default.** The flat functions fail when
  the destination exists; the class methods take `{ overwrite: true }`.
- **Keep sync calls small.** A sync read of a large file blocks the
  JavaScript thread. Use the async form or a stream for anything big.
- **Caches can disappear.** iOS and Android may clear the cache and temporary
  folders when space runs low. Keep anything you need in documents or
  application support.
- **Base64 is strict.** Base64 contents must be standard and padded, with no
  line breaks, or the write rejects with `E_FILE_ENCODING`.
- **Web storage is private.** Browser `fetch` and image elements cannot read
  `opfs://` URIs. Use the browser's `navigator.storage.getDirectory()` file
  handles for that, and expect quota or privacy settings to reject writes.
- **Not covered.** Watching for changes, upload and download tasks, Android
  content URIs, and shared app group containers are not part of this API.

## Examples

### Cache a download

```tsx examples/native/cachedImage.tsx
import { One } from 'one'

const { File, Paths } = One.FileSystem

export async function cachedImage(url: string, name: string) {
  const file = new File(Paths.cache, name)
  if (file.exists) return file.uri
  const response = await fetch(url)
  await file.write(new Uint8Array(await response.arrayBuffer()))
  return file.uri
}
```

The returned URI works as an image source. The cache folder suits it: the
system can reclaim the space, and the next call downloads it again.

### Copy a picked file into the app

```tsx examples/native/importFile.tsx
import { One } from 'one'

const { File, Directory, Paths } = One.FileSystem

export async function importFile(pickedUri: string) {
  const inbox = new Directory(Paths.document, 'inbox')
  inbox.create({ intermediates: true, idempotent: true })
  const source = new File(pickedUri)
  await source.copy(inbox, { overwrite: true })
  return new File(inbox, source.name)
}
```

Copying into a directory keeps the source's name. `idempotent` lets the
folder already exist, so the function is safe to call again.

### Read a large file in chunks

```tsx examples/native/countBytes.tsx
import { One } from 'one'

export async function countBytes(uri: string) {
  const reader = new One.FileSystem.File(uri).readableStream().getReader()
  let total = 0
  for (;;) {
    const { done, value } = await reader.read()
    if (done) return total
    total += value.length
  }
}
```

The stream reads 1024 bytes at a time and closes its handle when it ends,
so a large file never sits in memory whole. For a hash of the whole file,
`digest('SHA-256')` does the reading for you.

### Write files on every platform

```tsx examples/native/saveExport.tsx
import { One } from 'one'

export async function saveExport(json: string) {
  const { documents } = One.FileSystem.getDirectories()
  const folder = new URL('exports/', documents).href
  await One.FileSystem.makeDirectory(folder)
  await One.FileSystem.writeFile(new URL('latest.json', folder).href, json)
}
```

The flat functions are the part that also runs on web, where `documents` is
an `opfs://` folder, so shared code that must work in the browser uses them.

## Credit

The path and stream helpers are adapted from
[Expo FileSystem](https://github.com/expo/expo) and
[Node.js](https://github.com/nodejs/node).
