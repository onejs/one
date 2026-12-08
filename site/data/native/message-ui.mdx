---
title: Message UI
description: Compose mail and messages with the iOS system UI
---

`iOS.MFMailComposeViewController` and
`iOS.MFMessageComposeViewController` present Apple's mail and message
composers: your app fills in the message and the user sends it. Use them
for support emails and invite texts.

They are iOS only. On web the capability checks return `false` and
every other call throws. Android, macOS and Linux have no `one/ios`, so
keep these calls in `.ios.tsx` files or behind `process.env.ONE_PLATFORM`.
Simulators and devices without a mail account or Messages report
`false`, and One never falls back to another mail or SMS app.

## Usage

```tsx
import { iOS } from 'one/ios'

if (iOS.MFMailComposeViewController.canSendMail()) {
  const composer = new iOS.MFMailComposeViewController()
  composer.setToRecipients(['hello@example.com'])
  composer.setSubject('Hello')
  composer.setMessageBody('A message from the app', false)
  composer.mailComposeDelegate = {
    mailComposeController: (controller, result) => {
      // result.didFinishWith: cancelled, saved, sent or failed.
      // result.error preserves NSError domain, code and localizedDescription.
      void controller.dismiss()
    },
  }
  await composer.present()
}
```

The delegate owns dismissal. `present` resolves after presentation;
the result arrives separately on the delegate callback.

## How it works

The native controller stays owned by its delegate until the app
dismisses it. `present` adapts view controller presentation to the
current app presenter and resolves after the transition; `dismiss`
resolves after closing. Swift delegate argument labels become a
JavaScript object after the controller argument.

Mail's static `canSendMail` returns the SDK capability. The message
side adds `canSendText`, `canSendAttachments`, and `canSendSubject`,
plus `isSupportedAttachmentUTI` for attachment types. Attachments use
`ArrayBuffer` for native data and file URL strings for native URLs.
Message attachment results preserve the SDK success and failure
booleans, and `attachments` exposes the native URL and alternate
filename dictionaries as records.

Presentation without an active presenter rejects, as do duplicate
presentation and overlapping transitions. Mail or message presentation
on an incapable device rejects as unavailable. The message result is
cancelled, sent, or failed; mail adds saved.

```tsx
import { iOS } from 'one/ios'

if (iOS.MFMessageComposeViewController.canSendText()) {
  const composer = new iOS.MFMessageComposeViewController()
  composer.recipients = ['+15555550100']
  composer.body = 'Hello'
  composer.messageComposeDelegate = {
    messageComposeViewController: (controller, result) => {
      // result.didFinishWith: cancelled, sent or failed.
      void controller.dismiss()
    },
  }
  await composer.present()
}
```

## API reference

<PropsTable
  title="Mail controller"
  source="message-ui/types.ts#MFMailComposeController"
  data={[
    {
      "name": "mailComposeDelegate",
      "type": "MFMailComposeViewControllerDelegate<MFMailComposeController> | null",
      "description": "Receives result and optional NSError fields."
    },
    {
      "name": "setSubject",
      "type": "(subject: string) => void",
      "description": "Sets the mail subject."
    },
    {
      "name": "setToRecipients",
      "type": "(recipients: string[]) => void",
      "description": "Sets primary recipients."
    },
    {
      "name": "setCcRecipients",
      "type": "(recipients: string[]) => void",
      "description": "Sets copied recipients."
    },
    {
      "name": "setBccRecipients",
      "type": "(recipients: string[]) => void",
      "description": "Sets blind copied recipients."
    },
    {
      "name": "setMessageBody",
      "type": "(body: string, isHTML: boolean) => void",
      "description": "Sets plain text or HTML body."
    },
    {
      "name": "setPreferredSendingEmailAddress",
      "type": "(emailAddress: string) => void",
      "description": "Selects a preferred sending account."
    },
    {
      "name": "addAttachmentData",
      "type": "(attachment: ArrayBuffer, mimeType: string, fileName: string) => void",
      "description": "Adds native bytes with MIME type and filename."
    },
    {
      "name": "present",
      "type": "(animated?: boolean) => Promise<void>",
      "description": "Presents the configured system composer."
    },
    {
      "name": "dismiss",
      "type": "(animated?: boolean) => Promise<void>",
      "description": "Dismisses the system composer."
    }
  ]}
/>

<PropsTable
  title="Message controller"
  source="message-ui/types.ts#MFMessageComposeController"
  data={[
    {
      "name": "messageComposeDelegate",
      "type": "MFMessageComposeViewControllerDelegate<MFMessageComposeController> | null",
      "description": "Receives completion or cancellation."
    },
    {
      "name": "recipients",
      "type": "string[] | undefined",
      "description": "Recipient addresses; undefined clears them."
    },
    {
      "name": "body",
      "type": "string | undefined",
      "description": "Message body; undefined clears it."
    },
    {
      "name": "subject",
      "type": "string | undefined",
      "description": "Subject when supported; undefined clears it."
    },
    {
      "name": "attachments",
      "type": "readonly MessageAttachment[]",
      "description": "Native attachment URLs and alternate filenames. Read-only."
    },
    {
      "name": "disableUserAttachments",
      "type": "() => void",
      "description": "Disables attachment insertion by the user."
    },
    {
      "name": "addAttachmentData",
      "type": "(attachment: ArrayBuffer, typeIdentifier: string, filename: string) => boolean",
      "description": "Adds native bytes with a type identifier and filename."
    },
    {
      "name": "addAttachmentURL",
      "type": "(attachmentURL: string, withAlternateFilename?: string) => boolean",
      "description": "Adds a file URL with an optional display filename."
    },
    {
      "name": "present",
      "type": "(animated?: boolean) => Promise<void>",
      "description": "Presents the configured system composer."
    },
    {
      "name": "dismiss",
      "type": "(animated?: boolean) => Promise<void>",
      "description": "Dismisses the system composer."
    }
  ]}
/>

## Platform differences

| | iOS | Web | Android, macOS, Linux |
| --- | --- | --- | --- |
| Mail and message composers | System composer | Throws | `one/ios` missing |
| `canSendMail`, `canSendText` | Device capability | `false` | `one/ios` missing |

## Limits and gotchas

- **Check capability first.** Simulators and unconfigured devices
  report false. Never present without the check.
- **The delegate must dismiss.** Results never close the composer on
  their own. Dismiss from every result path.
- **No fallback composer.** An incapable device gets no substitute UI
  from this API. Offer your own contact path there.
- **Attachments are buffers and URLs.** Bytes go in as `ArrayBuffer`,
  files as file URL strings. Remote URLs need downloading first.
- **One presentation at a time.** Duplicates and overlapping
  transitions reject. Await presentation before presenting again.

## Examples

### Send a support email with a log

```tsx
import { iOS } from 'one/ios'

async function supportEmail(log: ArrayBuffer) {
  if (!iOS.MFMailComposeViewController.canSendMail()) return false
  const composer = new iOS.MFMailComposeViewController()
  composer.setToRecipients(['support@example.com'])
  composer.setSubject('Support request')
  composer.setMessageBody('Describe the issue below.\n\n', false)
  composer.addAttachmentData(log, 'text/plain', 'app.log')
  const sent = await new Promise<boolean>((resolve) => {
    composer.mailComposeDelegate = {
      mailComposeController: (controller, result) => {
        void controller.dismiss()
        resolve(result.didFinishWith === 'sent')
      },
    }
    void composer.present()
  })
  return sent
}
```

The promise bridges the delegate into async flow, resolving true only
for a sent message. Saved, cancelled, and failed drafts all resolve
false after dismissing.

### Invite by text message

```tsx
import { iOS } from 'one/ios'

async function inviteByText(phone: string, code: string) {
  if (!iOS.MFMessageComposeViewController.canSendText()) return
  const composer = new iOS.MFMessageComposeViewController()
  composer.recipients = [phone]
  composer.body = `Join me with code ${code}`
  composer.messageComposeDelegate = {
    messageComposeViewController: (controller) => {
      void controller.dismiss()
    },
  }
  await composer.present()
}
```

Prefilling recipient and body leaves the user one tap from sending.
The delegate ignores the result beyond dismissing, since the invite
flow needs no follow-up either way.
