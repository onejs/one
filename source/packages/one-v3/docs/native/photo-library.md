---
title: Photo Library
description: Save, browse, edit, and export photos and videos in the iOS photo library
---

`One.PhotoLibrary` reads and writes the system photo library: save
captures, browse asset metadata page by page, organize albums, mark
favorites, replace content in place, and export originals to files. Use it
when your app manages the library itself; to let someone attach one photo,
[Image Picker](image-picker.md) is simpler.

On iOS it uses `PHPhotoLibrary` from the Photos framework. On web there is
no library: permissions read denied, lists come back empty, and calls that
return a value reject. On macOS permissions read denied and every call
rejects. On Android it uses MediaStore: identifiers are content URIs,
assets page newest first, partial access through the selected-photos
grant reads `limited`, and saving needs no runtime permission, so add
access reads `authorized` once configured. Favorites, deletes and content
replacement show the system consent dialog for media the app did not
create. Android keeps no original after an edit, so `revertAssetContent`
rejects, and it has no albums: `listAlbums` is empty and the other album
calls reject. Linux has no implementation: `One.PhotoLibrary` is missing
there.

## Usage

```tsx
import { One } from 'one'

async function saveCapture(imageFileUri: string) {
  const permission = await One.PhotoLibrary.requestAddPermission()
  if (permission === 'authorized') {
    const assetId = await One.PhotoLibrary.saveImage(imageFileUri)
    console.log('Saved Photos asset', assetId)
  }
}
```

Saving needs only add permission. The save resolves with the new asset identifier once the library commits
the change.

## How it works

Two permissions split the API. Add-only covers `saveImage` and `saveVideo`.
Read/write covers everything else: listing, albums, favorites, deletion,
replacement, and export. Declare the messages your app uses in
`native.app.photoLibrary` before prebuild: `addOnly` becomes
`NSPhotoLibraryAddUsageDescription` and `readWrite` becomes
`NSPhotoLibraryUsageDescription` on iOS, plus a flag that stops the system
from showing the limited-access alert on its own, so your app chooses when
to call `presentLimitedLibraryPicker`. Calls without their message reject with
`E_PHOTO_LIBRARY_MANIFEST` before touching the library.

Reads fetch newest first in bounded pages: integer offset from 0 to
1,000,000 and integer limit from 1 to 100, defaulting to the first 50.
Each asset carries its identifier, media type, pixel size, duration,
optional creation date, and favorite and Live Photo flags. Metadata only;
no call returns image or video bytes. On iOS fetches run on a background
queue and writes commit through `performChanges`, resolving only after
Photos accepts the change. Deleting an asset removes it from the whole library and may show
a system confirmation; Photos can retain the item in Recently Deleted.

Saves accept local `file://` URIs produced by the file system, image
picker, or document picker, never network URLs, and resolve with the new
identifier. An app with read/write access can save without requesting
add-only access. Exports write to a unique temporary file and return its
`file://` URI: the untouched original, the visible edited image, or the
visible edited video. Each takes an `allowNetwork` flag, default false,
that permits an iCloud download; without it, a cloud-only asset fails
rather than using data. Content replacement keeps the asset identifier
and the original, so `revertAssetContent` restores it; Photos may ask the
user to confirm either edit. On web, permissions read denied, lists and
the picker return empty results, void writes resolve silently, and every
call that returns an asset, album, file, or identifier rejects.

## API reference

<PropsTable
  title="Methods: permissions"
  source="specs/OnePhotoLibrary.nitro.ts#OnePhotoLibrary"
  data={[
    {
      "name": "getAddPermissionStatus",
      "type": "() => PhotoLibraryPermissionStatus",
      "description": "The add-only status, without prompting."
    },
    {
      "name": "requestAddPermission",
      "type": "() => Promise<PhotoLibraryPermissionStatus>",
      "description": "Ask for add-only access for saving."
    },
    {
      "name": "getReadPermissionStatus",
      "type": "() => PhotoLibraryPermissionStatus",
      "description": "The read and write status, without prompting."
    },
    {
      "name": "requestReadPermission",
      "type": "() => Promise<PhotoLibraryPermissionStatus>",
      "description": "Ask for read and write access for browsing."
    },
    {
      "name": "presentLimitedLibraryPicker",
      "type": "() => Promise<string[]>",
      "description": "Let a limited user pick more assets. Resolves with the new ids."
    }
  ]}
/>

<PropsTable
  title="Methods: reading"
  source="specs/OnePhotoLibrary.nitro.ts#OnePhotoLibrary"
  data={[
    {
      "name": "listAssets",
      "type": "(offset: number, limit: number) => Promise<PhotoLibraryAssetPage>",
      "description": "One newest-first page. Defaults to offset 0, limit 50."
    },
    {
      "name": "getAsset",
      "type": "(identifier: string) => Promise<PhotoLibraryAsset>",
      "description": "Current metadata for one asset id."
    }
  ]}
/>

<PropsTable
  title="Methods: albums"
  source="specs/OnePhotoLibrary.nitro.ts#OnePhotoLibrary"
  data={[
    {
      "name": "listAlbums",
      "type": "(offset: number, limit: number) => Promise<PhotoLibraryAlbumPage>",
      "description": "User albums by title. Defaults to offset 0, limit 50."
    },
    {
      "name": "getAlbum",
      "type": "(identifier: string) => Promise<PhotoLibraryAlbum>",
      "description": "Current title for one album id."
    },
    {
      "name": "createAlbum",
      "type": "(title: string) => Promise<string>",
      "description": "Create an album. Resolves with its id. iOS only."
    },
    {
      "name": "renameAlbum",
      "type": "(identifier: string, title: string) => Promise<void>",
      "description": "Rename an album."
    },
    {
      "name": "listAlbumAssets",
      "type": "(identifier: string, offset: number, limit: number) => Promise<PhotoLibraryAssetPage>",
      "description": "One newest-first page of an album. Defaults to offset 0, limit 50."
    },
    {
      "name": "addAssetToAlbum",
      "type": "(albumIdentifier: string, assetIdentifier: string) => Promise<void>",
      "description": "Add an asset to an album."
    },
    {
      "name": "removeAssetFromAlbum",
      "type": "(albumIdentifier: string, assetIdentifier: string) => Promise<void>",
      "description": "Remove an asset from an album."
    },
    {
      "name": "deleteAlbum",
      "type": "(identifier: string) => Promise<void>",
      "description": "Delete the album, keeping its assets."
    }
  ]}
/>

<PropsTable
  title="Methods: writing"
  source="specs/OnePhotoLibrary.nitro.ts#OnePhotoLibrary"
  data={[
    {
      "name": "setFavorite",
      "type": "(identifier: string, favorite: boolean) => Promise<void>",
      "description": "Mark or unmark an asset as a favorite."
    },
    {
      "name": "deleteAsset",
      "type": "(identifier: string) => Promise<void>",
      "description": "Delete an asset from the whole library."
    },
    {
      "name": "replaceImageContent",
      "type": "(identifier: string, uri: string) => Promise<void>",
      "description": "Replace a still with an upright JPEG file. iOS only."
    },
    {
      "name": "replaceVideoContent",
      "type": "(identifier: string, uri: string) => Promise<void>",
      "description": "Replace a video with an upright movie file. iOS only."
    },
    {
      "name": "revertAssetContent",
      "type": "(identifier: string) => Promise<void>",
      "description": "Restore the original after a replace. iOS only."
    },
    {
      "name": "saveImage",
      "type": "(uri: string) => Promise<string>",
      "description": "Save a local image file. Resolves with the new id."
    },
    {
      "name": "saveVideo",
      "type": "(uri: string) => Promise<string>",
      "description": "Save a local video file. Resolves with the new id."
    }
  ]}
/>

<PropsTable
  title="Methods: export"
  source="specs/OnePhotoLibrary.nitro.ts#OnePhotoLibrary"
  data={[
    {
      "name": "exportOriginalAsset",
      "type": "(identifier: string, allowNetwork: boolean) => Promise<string>",
      "description": "Write the untouched original to a temp file. Network off by default."
    },
    {
      "name": "exportCurrentImage",
      "type": "(identifier: string, allowNetwork: boolean) => Promise<string>",
      "description": "Write the visible edited image to a temp file."
    },
    {
      "name": "exportCurrentVideo",
      "type": "(identifier: string, allowNetwork: boolean) => Promise<string>",
      "description": "Write the visible edited video to a temp file."
    }
  ]}
/>

<PropsTable
  title="Asset"
  source="specs/OnePhotoLibrary.nitro.ts#PhotoLibraryAsset"
  data={[
    {
      "name": "identifier",
      "type": "string",
      "description": "The stable id to pass to the other methods."
    },
    {
      "name": "mediaType",
      "type": "PhotoLibraryMediaType",
      "description": "Image, video, audio, or unknown."
    },
    {
      "name": "width",
      "type": "number",
      "description": "Pixel width of the asset."
    },
    {
      "name": "height",
      "type": "number",
      "description": "Pixel height of the asset."
    },
    {
      "name": "durationMs",
      "type": "number",
      "description": "Playback length in milliseconds."
    },
    {
      "name": "creationDateMs",
      "type": "number",
      "description": "Creation time, when the library knows it."
    },
    {
      "name": "isFavorite",
      "type": "boolean",
      "description": "Whether the asset is a favorite."
    },
    {
      "name": "isLivePhoto",
      "type": "boolean",
      "description": "Whether the asset is a Live Photo."
    }
  ]}
/>

<PropsTable
  title="Asset page"
  source="specs/OnePhotoLibrary.nitro.ts#PhotoLibraryAssetPage"
  data={[
    {
      "name": "assets",
      "type": "PhotoLibraryAsset[]",
      "description": "The assets on this page, newest first."
    },
    {
      "name": "totalCount",
      "type": "number",
      "description": "The assets visible to the app in total."
    }
  ]}
/>

<PropsTable
  title="Album"
  source="specs/OnePhotoLibrary.nitro.ts#PhotoLibraryAlbum"
  data={[
    {
      "name": "identifier",
      "type": "string",
      "description": "The stable id to pass to the album methods."
    },
    {
      "name": "title",
      "type": "string",
      "description": "The current album title."
    }
  ]}
/>

<PropsTable
  title="Album page"
  source="specs/OnePhotoLibrary.nitro.ts#PhotoLibraryAlbumPage"
  data={[
    {
      "name": "albums",
      "type": "PhotoLibraryAlbum[]",
      "description": "The albums on this page, by title."
    },
    {
      "name": "totalCount",
      "type": "number",
      "description": "The user albums in total."
    }
  ]}
/>

## Platform differences

| | iOS | Web | macOS |
| --- | --- | --- | --- |
| Permissions | Add-only and read/write | `denied` | `denied` |
| Saving | Needs add permission | Rejects | Rejects |
| Browsing | Needs read/write permission | Empty pages | Rejects |
| Albums, favorites, replacing | Yes | Resolve without doing anything | Reject |
| Limited picker | Returns the new picks | Empty list | Rejects |

## Limits and gotchas

- **Saves take files, not URLs.** The save methods accept local `file://`
  URIs only. Anything else rejects with `E_PHOTO_LIBRARY_URI`.
- **Pages shift as the library changes.** Offsets count positions in the
  current newest-first order, so an insert or delete between requests moves
  later pages. Re-read from the start after a change.
- **The limited picker returns only new picks.** The promise resolves with
  the ids added in that session, possibly none. Read the library again for
  the full visible set.
- **Exports are temp files you own.** Every export writes a file yours to
  keep, move, or delete. Delete it when finished.
- **Deletion may confirm and may linger.** The system can ask the user to
  confirm a delete, and Photos can keep the item in Recently Deleted.

## Examples

### Save a capture to the library

```tsx
import { useState } from 'react'
import { One } from 'one'

function SavePhoto({ fileUri }: { fileUri: string }) {
  const [saved, setSaved] = useState(false)

  async function save() {
    const permission = await One.PhotoLibrary.requestAddPermission()
    if (permission !== 'authorized') return
    await One.PhotoLibrary.saveImage(fileUri)
    setSaved(true)
  }

  return (
    <>
      <button type="button" onClick={save}>Save to library</button>
      {saved ? <span>Saved.</span> : null}
    </>
  )
}
```

Add-only permission is the smallest grant that can save. The button stays usable
after a deny, so the user can retry once they grant access in Settings.

### Browse the newest photos

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

type LibraryAsset = Awaited<ReturnType<typeof One.PhotoLibrary.listAssets>>['assets'][number]

function NewestPhotos() {
  const [assets, setAssets] = useState<LibraryAsset[]>([])

  useEffect(() => {
    async function load() {
      const permission = await One.PhotoLibrary.requestReadPermission()
      if (permission !== 'authorized' && permission !== 'limited') return
      const page = await One.PhotoLibrary.listAssets(0, 50)
      setAssets(page.assets)
    }
    load()
  }, [])

  return (
    <>
      {assets.map((asset) => (
        <span key={asset.identifier}>
          {asset.mediaType} {asset.width}x{asset.height}
          {asset.isLivePhoto ? ' live' : ''}
        </span>
      ))}
    </>
  )
}
```

Limited access still returns a page, restricted to the user's selection,
so both grants share the same listing path. An asset flagged live can be
shown with [`iOS.LivePhotoView`](ios-media.md#livephotoview).

### Export an original and clean up

```tsx
import { One } from 'one'

async function copyOriginal(identifier: string, share: (uri: string) => Promise<void>) {
  const uri = await One.PhotoLibrary.exportOriginalAsset(identifier)
  try {
    const info = await One.FileSystem.getInfo(uri)
    console.log('Exported bytes:', info.size)
    await share(uri)
  } finally {
    await One.FileSystem.delete(uri)
  }
}
```

The export lands in a temporary file outside the library, so reading it
needs no further permission. The `finally` deletes it once the share
finishes, keeping the temp directory from filling with exports.
