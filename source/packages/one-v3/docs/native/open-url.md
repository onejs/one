---
title: Opening URLs and Settings
description: Hand a link to the app that owns it, show the share sheet, or open your app's settings page
---

Three functions hand work to the system and let it take over: `One.Linking.open`
opens a link in whatever app handles it, `One.openShare` shows the share
sheet, and `One.openSettings` opens your app's page in Settings. On iOS,
macOS and Android the system takes over; on web they use a new tab and the
browser's share sheet. Linux has `Linking.open` and `openSettings` but no
`openShare`.

Use `Linking.open` to leave your app: a website in the browser, a phone number,
an email, a map, or another app's scheme. To show a page without leaving,
use [Browser](browser.md) instead.

## Usage

```tsx
import { One } from 'one'

function ContactRow({ phone, email }: { phone: string; email: string }) {
  return (
    <div style={{ flexDirection: 'row', gap: 8 }}>
      <button type="button" onClick={() => One.Linking.open(`tel:${phone}`)}>Call</button>
      <button type="button" onClick={() => One.Linking.open(`mailto:${email}`)}>Email</button>
      <button type="button" onClick={() => One.openShare({ message: `Reach me at ${email}` })}>Share</button>
    </div>
  )
}
```

All three resolve with nothing. Await them to catch the cases where they
reject.

## How it works

**Opening a URL on iOS.** The URL goes to `UIApplication.open`, and iOS
picks the app: Safari for `https`, Phone for `tel:`, Mail for `mailto:`, and
any app that registered the scheme. An `https` link to a site with an
installed app's universal link opens that app. The promise rejects when no
app takes the URL.

**Opening a URL on Android.** The URL is started as a view intent from
your activity. Android picks the app, or asks people to choose when several
can open it. The promise rejects when no installed app handles it.

**Sharing.** On iOS, `openShare` shows the activity sheet with the message
and the URL as separate items, so apps that take links get a real link, and
it resolves once the sheet closes. Android's share intent carries one
string, so the message and URL are joined with a line break; `title` becomes
the chooser's title. Android resolves as soon as the chooser opens.

**Settings.** `openSettings` opens your app's own page in Settings on iOS and
its app info screen on Android. That is where people turn on a permission
they denied earlier, once the system has stopped showing its prompt.

**Web.** `Linking.open` calls `window.open` with a new tab and no opener, and
resolves. `openShare` calls `navigator.share` with the title, message as
text, and URL. `openSettings` rejects: the web has no app settings page.

## API reference

| Function | Resolves |
| --- | --- |
| `Linking.open(url)` | Once the system takes the URL |
| `openShare(content)` | Once the sheet is shown or closed |
| `openSettings()` | Once Settings opens |

<PropsTable
  title="OpenShareContent"
  source="open/types.ts#OpenShareContent"
  data={[
    {
      "name": "title",
      "type": "string",
      "description": "The chooser title on Android and the share title on web. Ignored on iOS and macOS."
    },
    {
      "name": "message",
      "type": "string",
      "description": "The text to share."
    },
    {
      "name": "url",
      "type": "string",
      "description": "A link to share. On Android it goes on a new line after the message."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| URL with no app | Rejects | Rejects | Opens a tab |
| Share resolves | When closed | When shown | When done |
| Share cancel | Resolves | Not known | Rejects |
| URL in share | Its own item | In the text | Its own field |
| Settings page | Yes | App info | Rejects |

## Limits and gotchas

- **You can't tell shared from dismissed.** iOS resolves either way, and
  Android resolves before people choose. Don't count a resolved share as a
  completed one.
- **Share needs content.** On iOS and macOS a call with neither a message
  nor a URL rejects with `openShare: pass a message or a url`.
- **Web share is not everywhere.** Where the browser has no share sheet,
  `openShare` rejects with `openShare: this browser has no share sheet`. It
  also rejects when people cancel, and browsers allow it only from a tap.
- **Web can't see a blocked tab.** Opening without an opener leaves no
  handle to check, so `Linking.open` resolves even when the browser blocks the
  popup. Call it straight from a press handler.
- **The iOS simulator has no Phone app.** A `tel:` link resolves there
  without opening anything. Test call links on a device.
- **Your own scheme comes back to you.** A URL with your app's scheme opens
  your app again, as an incoming link.

## Examples

### Fall back when no app opens the link

```tsx
import { One } from 'one'

async function openInMaps(address: string) {
  const query = encodeURIComponent(address)
  const native = One.platform === 'ios' ? `maps://?q=${query}` : `geo:0,0?q=${query}`
  try {
    await One.Linking.open(One.platform === 'web' ? `https://maps.google.com/?q=${query}` : native)
  } catch {
    await One.Linking.open(`https://maps.google.com/?q=${query}`)
  }
}
```

The platform's maps app opens when there is one. If it rejects, the web map
opens in the browser instead, which every device has.

### Share a post with a copy fallback on web

```tsx
import { One } from 'one'

async function sharePost(title: string, url: string) {
  try {
    await One.openShare({ title, message: title, url })
  } catch (error) {
    if (One.platform === 'web' && !(error instanceof Error && error.name === 'AbortError')) {
      await One.Clipboard.setString(url)
    }
  }
}
```

A browser without a share sheet copies the link instead. The check skips
the copy when people simply cancelled, which browsers report as an
`AbortError`.

### Send people to Settings after a denial

```tsx
import { One } from 'one'
import * as UI from 'one/ui'

function DeniedPermissionPrompt({
  feature,
  open,
  onOpenChange,
}: {
  feature: string
  open: boolean
  onOpenChange: (open: boolean) => void
}) {
  return (
    <UI.AlertDialog.Root open={open} onOpenChange={onOpenChange}>
      <UI.AlertDialog.Popup>
        <UI.AlertDialog.Title>{feature} is off</UI.AlertDialog.Title>
        <UI.AlertDialog.Description>
          Turn on {feature} in Settings to use this.
        </UI.AlertDialog.Description>
        <UI.AlertDialog.Close>Not now</UI.AlertDialog.Close>
        <UI.Button onClick={() => One.openSettings()}>Open Settings</UI.Button>
      </UI.AlertDialog.Popup>
    </UI.AlertDialog.Root>
  )
}
```

Once the system stops showing a permission prompt, asking again does
nothing, so the alert explains why and opens the one place they can
change it.
