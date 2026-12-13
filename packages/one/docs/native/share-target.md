---
title: "Share Target"
description: "Receive shared text, URLs, and files from the iOS system share sheet via an App Group extension and One.ShareTarget."
---

`One.ShareTarget` reads what people shared into your app from Safari and other apps through your iOS Share Extension: links, text, images and files, saved as drafts in an App Group container.

## Configure the iOS Share Extension

Declare `native.app.ios.shareExtension` in `one.config.ts` with an App Group shared between the host app and the extension target:

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  app: { name: 'ReadingList' },
  native: {
    app: {
      ios: {
        bundleId: 'com.example.readinglist',
        shareExtension: {
          appGroup: 'group.com.example.readinglist',
          displayName: 'Reading List',
          principalClass: 'ReadingListShareController',
          sources: ['native/ReadingListShareController.swift'],
          accepts: { text: true, webURLs: 1 },
        },
      },
    },
  },
} satisfies OneProjectOptions
```

In Swift, subclass `OneShareTargetViewController`, override `configuration` with your App Group and accepted UTIs, and override `makeAdapter()` to return your `OneShareTargetAdapter`. One builds the extension into `PlugIns/OneShareExtension.appex` under `<bundleId>.share`.

## Reading and clearing shared drafts

When your app launches or returns to the foreground, read pending drafts from the shared App Group container and discard each one after importing it:

```ts fileName=lib/importShared.ts
import { One } from 'one'

type ShareTargetDraft = Awaited<ReturnType<typeof One.ShareTarget.getDrafts>>[number]

const APP_GROUP = 'group.com.example.readinglist'

export async function consumeSharedDrafts(
  onImport: (draft: ShareTargetDraft) => Promise<void>,
) {
  const drafts = await One.ShareTarget.getDrafts(APP_GROUP)
  for (const draft of drafts) {
    await onImport(draft)
    await One.ShareTarget.discardDraft(APP_GROUP, draft.id)
  }
}
```

## API reference

| Method | Signature | Description |
| --- | --- | --- |
| `getDrafts` | `(appGroup: string) => Promise<ShareTargetDraft[]>` | All pending drafts in the App Group container. |
| `discardDraft` | `(appGroup: string, submissionId: string) => Promise<void>` | Deletes a draft and its staged files once you have imported it. |

### `ShareTargetDraft` and `ShareTargetItem`

```ts
type ShareTargetSharedFile = {
  url: string
  name: string
  mimeType: string
  byteCount: number
}

type ShareTargetItem =
  | { kind: 'text'; text: string }
  | { kind: 'url'; url: string }
  | { kind: 'file'; file: ShareTargetSharedFile }

type ShareTargetDraft = {
  id: string
  destinationId: string | null
  text: string
  createdAt: number
  pendingDelivery: boolean | null
  items: ShareTargetItem[]
}
```

## Platform differences

| Capability | iOS | macOS | Android | Linux | Web |
| --- | --- | --- | --- | --- | --- |
| Share extension and drafts | Yes, through an App Group | Rejects | Share intents, kept in the app | Missing | Rejects |

On Android the same `native.app.ios.shareExtension.accepts` list adds
share intent filters to the app, so it shows up in the system share sheet
for those types. There is no compose screen and the Swift sources are not
used: each share becomes a draft right away, with its shared text and
copied files, `destinationId` and `pendingDelivery` `null`, and the
`appGroup` argument is ignored. Read drafts when the app opens or comes to
the foreground. On Linux `One.ShareTarget` does not exist, so keep calls
behind `process.env.ONE_PLATFORM`.

## Related

- [Share (outbound share sheet)](share.md)
- [App State and Linking](app-state.md)
- [Native capabilities](../native.md#ios-share-extension)
