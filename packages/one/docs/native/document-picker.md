---
title: Document Picker
description: Pick arbitrary files through the system document picker
---

`One.DocumentPicker.getDocument` opens the system file picker and returns
copies of the chosen files in the app cache. Use it for PDFs, archives and
other documents; for photos and camera captures, use the
[image picker](image-picker.md).

iOS opens `UIDocumentPickerViewController` in copy mode, Android fires
`ACTION_OPEN_DOCUMENT`, macOS shows an `NSOpenPanel`, Linux shows a GTK
file chooser, and web opens a file dialog. No platform asks for a
permission.

On macOS, `One.DocumentPicker.getDirectory` picks a folder. The app reads
and writes inside it in place with [`One.FileSystem`](file-system.md), and
keeps that access after it restarts.

## Usage

```tsx
import { One } from 'one'

const picked = await One.DocumentPicker.getDocument({
  type: ['application/pdf', 'image/*'],
  multiple: false,
})
if (!picked.canceled) {
  const [first] = picked.assets
  console.log(first.uri, first.name, first.mimeType, first.size)
}
```

`type` is one mime type or a list, exact or wildcard, and defaults to
`*/*`. Backing out resolves `{ canceled: true, assets: null }`; it does
not throw.

## How it works

Options are checked before any picker opens, the same way on every
platform: the type list is lowercased and deduplicated, `multiple`
defaults to false, and an empty list, a string that is not shaped like a
mime type, or a non-boolean `multiple` throws synchronously. On iOS and
macOS each mime type maps to a `UTType` filter; on Android the list
becomes the intent's type filter; on web it becomes the file input's
`accept`, with `*/*` mapping to an empty `accept` that offers every file.

Native platforms copy each picked file into the app cache, so the
returned `file://` URIs stay readable after the picker closes and need no
security-scoped access. Each asset carries the cached URI, the display
name the provider reported, and the mime type and byte size when the
platform reports them. Read a picked file with `fetch(uri)`; `text()`,
`arrayBuffer()` and `blob()` all work, so no file system call is needed.
On web the URIs are blob URLs for the chosen files.

On iOS, Android and macOS one pick runs at a time: a second call while the
picker is open rejects. On Android the document and image pickers share
that slot. Failures reject with an error `code`: `E_DOCUMENT_PICKER_FAILED`
on iOS and macOS, `E_MEDIA_PICKER_BUSY` or `E_MEDIA_PICKER` on Android.

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "getDocument",
      "type": "(options?: DocumentPickerOptions) => Promise<DocumentPickerResult>",
      "description": "Pick files. With no options, offers every file and allows one."
    },
    {
      "name": "getDirectory",
      "type": "() => Promise<DocumentPickerDirectoryResult>",
      "description": "Pick one folder on macOS. Resolves { canceled: false, directory } with a One.FileSystem.Directory, or { canceled: true, directory: null }. Rejects with E_DOCUMENT_PICKER_UNAVAILABLE on other platforms."
    }
  ]}
/>

<PropsTable
  title="Options"
  source="document-picker/types.ts#DocumentPickerOptions"
  data={[
    {
      "name": "type",
      "type": "string | string[]",
      "description": "Mime types to offer, exact or wildcard. Default */*."
    },
    {
      "name": "multiple",
      "type": "boolean",
      "description": "Allow more than one file. Default false."
    }
  ]}
/>

<PropsTable
  title="Picked file"
  source="document-picker/types.ts#DocumentPickerAsset"
  data={[
    {
      "name": "uri",
      "type": "string",
      "description": "The cached copy as a file URI; a blob URL on web."
    },
    {
      "name": "name",
      "type": "string",
      "description": "The display name the provider reported."
    },
    {
      "name": "mimeType",
      "type": "string",
      "description": "The mime type, when the platform reports it."
    },
    {
      "name": "size",
      "type": "number",
      "description": "Size in bytes, when the platform reports it."
    }
  ]}
/>

<PropsTable
  title="Picked result"
  source="document-picker/types.ts#DocumentPickerSuccessResult"
  data={[
    {
      "name": "canceled",
      "type": "false",
      "description": "False when files were picked."
    },
    {
      "name": "assets",
      "type": "DocumentPickerAsset[]",
      "description": "The picked files."
    }
  ]}
/>

<PropsTable
  title="Canceled result"
  source="document-picker/types.ts#DocumentPickerCanceledResult"
  data={[
    {
      "name": "canceled",
      "type": "true",
      "description": "True when the picker was dismissed."
    },
    {
      "name": "assets",
      "type": "null",
      "description": "Null when the picker was dismissed."
    }
  ]}
/>

## Platform differences

| | iOS | macOS | Android | Linux | Web |
| --- | --- | --- | --- | --- | --- |
| Picker | Document picker | `NSOpenPanel` | System document UI | GTK file chooser | File dialog |
| Results | Cache file URIs | Cache file URIs | Cache file URIs | Cache file URIs | Blob URLs |
| Permission | None | None | None | None | None |

## Limits and gotchas

- **Picks are copies in cache.** The system can evict cache files. Copy
  anything you keep to permanent storage.
- **Canceling is not an error.** A dismissed picker resolves with
  `canceled: true`. Branch on the flag, not on a catch.
- **One picker at a time.** Await each pick before offering the next.
- **A picked folder stays accessible.** Store `directory.uri` and create
  `new One.FileSystem.Directory(uri)` after a restart. A Mac App Store app
  needs the `com.apple.security.files.user-selected.read-write` and
  `com.apple.security.files.bookmarks.app-scope` entitlements. Access ends
  when the user moves or deletes the folder.
- **Bad options throw before any UI.** An empty type list, a string that
  is not a mime type, or a non-boolean `multiple` throws synchronously.

## Examples

### Attach a PDF to a form

```tsx examples/native/PdfAttachment.tsx
import { useState } from 'react'
import { One } from 'one'

export function PdfAttachment({ onAttach }: { onAttach: (uri: string) => void }) {
  const [name, setName] = useState('')

  async function attach() {
    const picked = await One.DocumentPicker.getDocument({ type: 'application/pdf' })
    if (picked.canceled) return
    const [first] = picked.assets
    if (!first) return
    setName(first.name)
    onAttach(first.uri)
  }

  return (
    <>
      <button type="button" onClick={attach}>Attach a PDF</button>
      {name ? <span>Attached {name}</span> : null}
    </>
  )
}
```

The filter offers only PDFs. Canceling returns early and keeps any
earlier attachment.

### Read a picked text file

```tsx examples/native/readTextFile.tsx
import { One } from 'one'

export async function readTextFile(): Promise<string | undefined> {
  const picked = await One.DocumentPicker.getDocument({ type: 'text/*' })
  if (picked.canceled) return undefined
  const [first] = picked.assets
  if (!first) return undefined
  return (await fetch(first.uri)).text()
}
```

### Save notes into a folder on macOS

```tsx fileName=components/NotesFolder.macos.tsx
import { useState } from 'react'
import { One } from 'one'

export function NotesFolder() {
  const [folder, setFolder] = useState<string | null>(null)
  return (
    <button
      onClick={async () => {
        const picked = await One.DocumentPicker.getDirectory()
        if (picked.canceled) return
        await new One.FileSystem.File(picked.directory, 'today.md').write('# Today')
        setFolder(picked.directory.uri)
      }}
    >
      {folder ?? 'Choose a notes folder'}
    </button>
  )
}
```
