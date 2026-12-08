---
title: Clipboard
description: Copy and paste text, HTML, images, and URLs, and hear when the clipboard changes
---

`One.Clipboard` reads and writes the system clipboard: plain text, HTML,
images, and on iOS URLs. It is `UIPasteboard` on iOS, `ClipboardManager` on
Android, and the async Clipboard API in the browser.

Every method returns a promise, and the same calls work on all three
platforms. What a platform cannot do resolves an empty value instead of
throwing, so shared code needs no platform checks.

## Usage

```tsx
import { One } from 'one'

function CopyLink({ url }: { url: string }) {
  return (
    <button type="button" onClick={() => One.Clipboard.setString(url)}>
      <span>Copy link</span>
    </button>
  )
}
```

`setString` resolves `true` once the text is on the clipboard, or `false` on
web when the browser refuses.

## How it works

**Native calls.** iOS calls `UIPasteboard.general` directly from
JavaScript through One's UIKit bindings. Android goes through the host's
clipboard service and uses the primary clip; reading it as text also turns
a copied link or rich text into text.

**Text and HTML.** `setString(text, { inputFormat: 'html' })` writes one item
with an HTML version and a plain version, so apps that paste rich text get
the formatting and the rest get the text. `getString({ preferredFormat:
'html' })` returns the HTML when there is some, and the plain text otherwise.

**Images.** `setImage` takes base64 image data and decodes it before writing,
so bad data rejects. Android writes the image to a PNG file in the app's cache
and puts a content URI on the clipboard, which other apps read through One's
file provider. `getImage` encodes whatever image is on the clipboard as PNG
or JPEG and returns it as a data URI with its pixel size, ready for an image
`source`.

**URLs.** iOS keeps URLs as their own type, so `setUrl`, `getUrl`, and
`hasUrl` work there. Android and web have no separate URL type: the three
calls resolve nothing, `null`, and `false`.

**Change events.** The first `addListener` starts one native observer:
`UIPasteboard.changedNotification` on iOS and a primary clip listener on
Android. Each change calls every subscriber with the content types now on
the clipboard. Removing the last subscription stops the observer.

## API reference

| Method | Resolves |
| --- | --- |
| getString(options?) | The text, or an empty string |
| setString(text, options?) | Whether it was written |
| hasString() | Whether there is text |
| getImage(options) | The image, or null |
| setImage(base64) | Once written |
| hasImage() | Whether there is an image |
| getUrl() | The URL, or null |
| setUrl(url) | Once written |
| hasUrl() | Whether there is a URL |
| addListener(listener) | A subscription, at once |

<PropsTable
  title="ClipboardGetImageOptions"
  source="clipboard/types.ts#ClipboardGetImageOptions"
  data={[
    {
      "name": "format",
      "required": true,
      "type": "\"png\" | \"jpeg\"",
      "description": "The encoding of the returned data."
    },
    {
      "name": "jpegQuality",
      "type": "number",
      "default": "1",
      "description": "From 0 to 1. JPEG only."
    }
  ]}
/>

<PropsTable
  title="ClipboardImage"
  source="clipboard/types.ts#ClipboardImage"
  data={[
    {
      "name": "data",
      "type": "string",
      "description": "A data URI, with its data:image prefix."
    },
    {
      "name": "size",
      "type": "{ width: number; height: number }",
      "description": "The size in pixels."
    }
  ]}
/>

<PropsTable
  title="ClipboardEvent"
  source="clipboard/types.ts#ClipboardEvent"
  data={[
    {
      "name": "contentTypes",
      "type": "ClipboardContentType[]",
      "description": "Any of plain-text, html, image, and url."
    }
  ]}
/>

`getString` takes `{ preferredFormat }` and `setString` takes
`{ inputFormat }`, each `'plainText'` by default or `'html'`.

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Text and HTML | Yes | Yes | Yes |
| Images | Yes | As a cached PNG file | Where allowed |
| URLs | Yes | Empty | Empty |
| Change events | Yes | Yes | Never fire |

## Limits and gotchas

- **Reading can show a paste notice on iOS.** Reading content another app
  copied shows the system's paste banner or prompt. `hasString`, `hasImage`,
  and `hasUrl` check without reading, so use them to decide whether to offer
  a paste button.
- **Don't read on every change.** A listener tells you what types arrived.
  Read only when people ask to paste, both to avoid the iOS notice and
  because reading a large image means encoding it to base64.
- **Images are re-encoded.** `getImage` returns a fresh PNG or JPEG of the
  pixels, not the original file, so metadata is gone.
- **Web needs permission and focus.** Browsers allow clipboard access only on
  a secure page, and reads usually only in response to a user action. A
  refusal resolves an empty string, `false`, or `null` rather than throwing.
- **Bad arguments throw.** Non-string text, an empty image string, a format
  other than png or jpeg, and a quality outside 0 to 1 throw synchronously,
  the same on every platform.

## Examples

### Offer paste only when there is text

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

function PasteButton({ onPaste }: { onPaste: (text: string) => void }) {
  const [hasText, setHasText] = useState(false)

  useEffect(() => {
    One.Clipboard.hasString().then(setHasText)
    const subscription = One.Clipboard.addListener(({ contentTypes }) => {
      setHasText(contentTypes.includes('plain-text'))
    })
    return () => subscription.remove()
  }, [])

  return (
    <button type="button" disabled={!hasText}
      onClick={async () => onPaste(await One.Clipboard.getString())}>Paste</button>
  )
}
```

The button follows the clipboard without reading it, so iOS shows its paste
notice only when someone taps Paste.

### Copy formatted text

```tsx
import { One } from 'one'

async function copyQuote(author: string, quote: string) {
  await One.Clipboard.setString(`<blockquote>${quote}</blockquote><p>${author}</p>`, { inputFormat: 'html' })
}
```

Mail and notes apps paste the block quote with its formatting. Apps that
take only plain text get the same string as text.

### Paste an image into a preview

```tsx
import { useState } from 'react'
import { One } from 'one'

function PasteImage() {
  const [uri, setUri] = useState<string | null>(null)
  return (
    <div>
      <button type="button" onClick={async () => {
          const image = await One.Clipboard.getImage({ format: 'jpeg', jpegQuality: 0.8 })
          setUri(image?.data ?? null)
        }}>Paste image</button>
      {uri && <img src={uri} style={{ width: 200, height: 200 }}  alt="" />}
    </div>
  )
}
```

The data URI goes straight into `source`. JPEG at 0.8 keeps the string much
smaller than PNG for photos.
