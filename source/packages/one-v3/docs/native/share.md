---
title: Share
description: Share text, links, and files through the system share sheet, and learn whether people finished
---

`One.Share.share` opens the system share sheet with any mix of text, links,
and files, and resolves once people finish or cancel. On iOS it is
`UIActivityViewController`, on macOS the system share picker, and on web
`navigator.share`. Android and Linux have no implementation: `One.Share` is
missing there. On Android, `One.openShare` (see below) shares text and a
link.

Use it to share files, or when you need to know the outcome.
For a quick message and link, `One.openShare` on
[Opening URLs and Settings](open-url.md) is simpler; for a share button
with a fixed item, `iOS.ShareLink` draws the system control.

## Usage

```tsx
import { One } from 'one'

function ShareInvite({ code }: { code: string }) {
  return (
    <button type="button" onClick={async () => {
        const result = await One.Share.share([
          { type: 'text', value: `Join me with code ${code}` },
          { type: 'url', value: `https://example.com/invite/${code}` },
        ])
        if (result.completed) console.log('Shared via', result.activityType ?? 'a system action')
      }}>Invite a friend</button>
  )
}
```

## How it works

**Items.** Each item is `text`, `url`, or `file`. Text must not be blank. A
URL must be absolute and not a `file://` URL. A file must be a `file://` URI
to a file that exists. Every item is checked before the sheet opens, and the
first bad one rejects the call.

**iOS.** Each item becomes its own activity item, so a link arrives as a real
URL and a file as an attachment. The sheet presents over the top-most screen,
centered on iPad. The promise resolves when the sheet closes: `completed` is
true when people finished an action, and `activityType` names it, such as
`com.apple.UIKit.activity.Mail` or another app's share extension.

**One sheet at a time.** A second call while a sheet is open rejects with
`E_SHARE_BUSY`. The sheet needs the app in the
foreground; otherwise the call rejects with `E_SHARE_PRESENTATION`.

**Web.** Text items join with line breaks, the URL goes in its own field, and
files are fetched and passed as `File` objects. Cancelling resolves
`{ completed: false }`. Browsers allow only one URL per share and never say
which app was picked.

## API reference

| Function | Resolves |
| --- | --- |
| `share(items)` | What people did with the sheet |

<PropsTable
  title="ShareItem"
  source="specs/OneShare.nitro.ts#ShareItem"
  data={[
    {
      "name": "type",
      "type": "ShareItemType",
      "description": "text, url, or file."
    },
    {
      "name": "value",
      "type": "string",
      "description": "The text, the absolute URL, or the file URI."
    }
  ]}
/>

<PropsTable
  title="ShareResult"
  source="specs/OneShare.nitro.ts#ShareResult"
  data={[
    {
      "name": "completed",
      "type": "boolean",
      "description": "Whether people finished sharing."
    },
    {
      "name": "activityType",
      "type": "string",
      "description": "Which action or app, when the platform says."
    }
  ]}
/>

Native failures reject with these codes. On web the same failures reject
with a message and no code.

| Code | Means |
| --- | --- |
| `E_SHARE_ITEMS` | No items, or blank text |
| `E_SHARE_URL` | A URL of the wrong kind for its type |
| `E_SHARE_FILE` | The file is missing, a folder, or not shareable |
| `E_SHARE_BUSY` | A share sheet is already open |
| `E_SHARE_PRESENTATION` | Nothing on screen to present from |
| `E_SHARE_FAILED` | The system reported an error |

## Platform differences

| | iOS | Web |
| --- | --- | --- |
| Items | Separate | One URL, joined text |
| Files from | Anywhere readable | Blob, data, or web URLs |
| `completed` means | An action finished | The share resolved |
| `activityType` | The action's name | Never |

## Limits and gotchas

- **Completed is a hint.** It means an action finished, not that the
  message reached anyone. Don't grant rewards on it alone.
- **Call it from a tap.** The sheet needs the app active and no screen
  transition running. Calling during a navigation animation rejects with
  `E_SHARE_PRESENTATION`.
- **Web is stricter.** Browsers need a user gesture and support for the
  share API; without it the call rejects. More than one URL, a `file://`
  file, or files the browser refuses all reject before the sheet opens.

## Examples

### Share a file the app created

```tsx
import { One } from 'one'

const { File, Paths } = One.FileSystem

async function shareReport(csv: string) {
  const file = new File(Paths.cache, 'report.csv')
  await file.write(csv)
  return One.Share.share([{ type: 'file', value: file.uri }])
}
```

The file is written to the cache folder first, so it exists as a
`file://` URI before the sheet opens.

### Share a photo with a caption

```tsx
import { One } from 'one'

async function sharePhoto(caption: string) {
  const picked = await One.ImagePicker.launchLibrary()
  if (picked.canceled) return null
  return One.Share.share([
    { type: 'file', value: picked.assets[0].uri },
    { type: 'text', value: caption },
  ])
}
```

Picked assets are already copies in the app cache, so they share directly.
Apps that accept both take the photo and the caption together.
