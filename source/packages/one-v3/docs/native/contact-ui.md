---
title: Contact UI
description: View, create, and edit contacts in the system Contacts UI
---

`iOS.CNContactViewController` presents ContactsUI's contact card or
editor inside a navigation controller. Use it when people should see and
edit a contact in Apple's own UI; for reads and writes behind your own
screens, use [`One.Contacts`](contacts.md).

It is iOS only: `CNContactViewController`, `CNMutableContact`, and
`CNContactStore` throw when constructed anywhere else.

## Usage

```tsx
import { iOS } from 'one/ios'

const draft = new iOS.CNMutableContact()
draft.givenName = 'Ada'
draft.familyName = 'Lovelace'
const controller = new iOS.CNContactViewController({ forNewContact: draft })
controller.contactStore = new iOS.CNContactStore()
controller.delegate = {
  contactViewController: async (sender, { didCompleteWith }) => {
    // undefined means Cancel; otherwise this is the native saved contact.
    await sender.dismiss()
  },
}
await controller.present()
```

The initializer takes `{ forContact }`, `{ forUnknownContact }`, or
`{ forNewContact }`; pass `{ forNewContact: undefined }` for an empty new
contact. Set `native.app.contacts.usage` before prebuild; it becomes
`NSContactsUsageDescription`.

## How it works

The delegate owns dismissal, as in ContactsUI. `present` resolves once the
controller is on screen, before Save or Cancel. Completion maps
`contactViewController(_:didCompleteWith:)` to a callback with a
`{ didCompleteWith }` object: the saved contact, or undefined on Cancel. It
fires at most once per presentation. Swiping the sheet away calls nothing.

To show an existing contact, fetch it with the keys the card requires.
`One.Contacts` can request permission and find identifiers, but its plain
records are not native contacts:

```tsx
import { One } from 'one'
import { iOS } from 'one/ios'

async function viewContact(identifier: string) {
  await One.Contacts.requestPermission()
  const store = new iOS.CNContactStore()
  const contact = await store.unifiedContact({
    withIdentifier: identifier,
    keysToFetch: [iOS.CNContactViewController.descriptorForRequiredKeys()],
  })
  const viewer = new iOS.CNContactViewController({ forContact: contact })
  viewer.contactStore = store
  viewer.allowsEditing = false
  await viewer.present()
}
```

`unifiedContact` returns a promise and takes its arguments as an object.
`keysToFetch` takes Contacts key strings and native key descriptors. The
initializer throws for a contact fetched without the required keys, before
ContactsUI could raise its own exception. Fetching honors the app's
contacts access, limited access included.

Fetched results are native contacts. The bound subset covers the
identifier, the name and organization fields, `isKeyAvailable`, and
`mutableCopy`. A mutable copy is independent, keeps the contact's
identifier, and starts unset fields as empty strings. Reading or changing a
field that was not fetched throws, and changing a fetched contact needs
`mutableCopy` first. Phone numbers, addresses, images, dates, and other
properties stay editable in the card but are not exposed to JavaScript.

Configure the card with `displayedPropertyKeys`, `alternateName`,
`message`, `allowsEditing`, `allowsActions`, `shouldShowLinkedContacts`,
and `highlightProperty`; anything you leave alone keeps ContactsUI's
default. Assigning `contactStore = undefined` clears the store. Parent
groups and containers are not bound. The synchronous
`shouldPerformDefaultActionFor` delegate method is not bound either,
because JavaScript callbacks run on a different thread from UIKit; its
default behavior stays, and `allowsActions = false` turns actions off.

## API reference

<PropsTable
  title="Contact values"
  source="contact-ui/types.ts#CNContactValue"
  data={[
    {
      "name": "identifier",
      "type": "string",
      "description": "Native contact identifier."
    },
    {
      "name": "namePrefix",
      "type": "string",
      "description": "Name prefix."
    },
    {
      "name": "givenName",
      "type": "string",
      "description": "Given name."
    },
    {
      "name": "middleName",
      "type": "string",
      "description": "Middle name."
    },
    {
      "name": "familyName",
      "type": "string",
      "description": "Family name."
    },
    {
      "name": "nameSuffix",
      "type": "string",
      "description": "Name suffix."
    },
    {
      "name": "nickname",
      "type": "string",
      "description": "Nickname."
    },
    {
      "name": "organizationName",
      "type": "string",
      "description": "Organization name."
    },
    {
      "name": "jobTitle",
      "type": "string",
      "description": "Job title."
    },
    {
      "name": "isKeyAvailable",
      "type": "(key: string) => boolean",
      "description": "Whether the SDK fetched the property."
    },
    {
      "name": "mutableCopy",
      "type": "() => CNMutableContactValue",
      "description": "Independent native mutable copy."
    }
  ]}
/>

<PropsTable
  title="Mutable contact fields"
  source="contact-ui/types.ts#CNMutableContactValue"
  data={[
    {
      "name": "namePrefix",
      "type": "string",
      "description": "Mutable name prefix."
    },
    {
      "name": "givenName",
      "type": "string",
      "description": "Mutable given name."
    },
    {
      "name": "middleName",
      "type": "string",
      "description": "Mutable middle name."
    },
    {
      "name": "familyName",
      "type": "string",
      "description": "Mutable family name."
    },
    {
      "name": "nameSuffix",
      "type": "string",
      "description": "Mutable name suffix."
    },
    {
      "name": "nickname",
      "type": "string",
      "description": "Mutable nickname."
    },
    {
      "name": "organizationName",
      "type": "string",
      "description": "Mutable organization name."
    },
    {
      "name": "jobTitle",
      "type": "string",
      "description": "Mutable job title."
    }
  ]}
/>

<PropsTable
  title="Store"
  source="contact-ui/types.ts#CNContactStoreValue"
  data={[
    {
      "name": "unifiedContact",
      "type": "(options: CNContactFetchOptions) => Promise<CNContactValue>",
      "description": "Fetches a native contact with the requested keys."
    }
  ]}
/>

<PropsTable
  title="Fetch arguments"
  source="contact-ui/types.ts#CNContactFetchOptions"
  data={[
    {
      "name": "withIdentifier",
      "required": true,
      "type": "string",
      "description": "Stored contact identifier."
    },
    {
      "name": "keysToFetch",
      "required": true,
      "type": "(string | CNKeyDescriptor)[]",
      "description": "SDK string keys and required-key descriptors."
    }
  ]}
/>

<PropsTable
  title="Controller"
  source="contact-ui/types.ts#CNContactController"
  data={[
    {
      "name": "contact",
      "type": "CNContactValue",
      "description": "Native displayed contact, readonly."
    },
    {
      "name": "delegate",
      "type": "CNContactViewControllerDelegate | null",
      "description": "Receives saved contact or cancellation."
    },
    {
      "name": "contactStore",
      "type": "CNContactStoreValue | undefined",
      "description": "SDK store used for edits and additions."
    },
    {
      "name": "displayedPropertyKeys",
      "type": "string[] | undefined",
      "description": "Visible SDK property keys; undefined shows all."
    },
    {
      "name": "alternateName",
      "type": "string | undefined",
      "description": "Display name when no contact name exists."
    },
    {
      "name": "message",
      "type": "string | undefined",
      "description": "Message displayed under the name."
    },
    {
      "name": "allowsEditing",
      "type": "boolean",
      "description": "SDK editing permission for the card."
    },
    {
      "name": "allowsActions",
      "type": "boolean",
      "description": "Whether native contact actions appear."
    },
    {
      "name": "shouldShowLinkedContacts",
      "type": "boolean",
      "description": "Whether linked contacts appear."
    },
    {
      "name": "highlightProperty",
      "type": "(withKey: string, identifier?: string) => void",
      "description": "Highlights a property or labeled-value identifier."
    },
    {
      "name": "present",
      "type": "(animated?: boolean) => Promise<void>",
      "description": "Presents native navigation and contact UI; animated defaults to true."
    },
    {
      "name": "dismiss",
      "type": "(animated?: boolean) => Promise<void>",
      "description": "Dismisses the native UI; animated defaults to true."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| UI | Contacts card | Throws | Throws |
| Store | Native fetch | Throws | Throws |
| Editing | Native editor | None | None |

## Limits and gotchas

- **The delegate must dismiss.** Nothing auto-dismisses on Save or
  Cancel. Always dismiss from the completion callback.
- **Fetch keys before viewing.** The initializer throws for a contact
  without the required keys. Include
  `CNContactViewController.descriptorForRequiredKeys()`.
- **Unfetched fields throw.** Check `isKeyAvailable` before reading a
  field the fetch may have skipped.
- **Mutate copies, not results.** Fetched contacts are immutable;
  `mutableCopy` first, then edit.
- **Only names reach JavaScript.** Numbers, addresses, and images are
  editable in the card but not readable here.
- **Swiping the sheet away is silent.** The delegate gets neither Save nor
  Cancel.

## Examples

### Save a new contact from a draft

```tsx
import { iOS } from 'one/ios'

async function saveContact(givenName: string, familyName: string) {
  const draft = new iOS.CNMutableContact()
  draft.givenName = givenName
  draft.familyName = familyName
  const controller = new iOS.CNContactViewController({ forNewContact: draft })
  controller.contactStore = new iOS.CNContactStore()
  const saved = await new Promise<string | undefined>((resolve) => {
    controller.delegate = {
      contactViewController: async (sender, { didCompleteWith }) => {
        await sender.dismiss()
        resolve(didCompleteWith?.identifier)
      },
    }
    void controller.present()
  })
  return saved
}
```

The promise resolves with the identifier on Save and undefined on Cancel.
A sheet swiped away calls nothing, so this promise stays pending; keep that
in mind before awaiting it in a flow that must continue. Assigning the
store lets the editor save the new contact.

### Show a read-only contact card

```tsx
import { One } from 'one'
import { iOS } from 'one/ios'

async function showCard(identifier: string) {
  await One.Contacts.requestPermission()
  const store = new iOS.CNContactStore()
  const contact = await store.unifiedContact({
    withIdentifier: identifier,
    keysToFetch: [iOS.CNContactViewController.descriptorForRequiredKeys()],
  })
  const card = new iOS.CNContactViewController({ forContact: contact })
  card.contactStore = store
  card.allowsEditing = false
  card.allowsActions = false
  card.delegate = {
    contactViewController: async (sender) => {
      await sender.dismiss()
    },
  }
  await card.present()
}
```

With editing and actions off the card only shows the contact. The delegate
still dismisses it when Done is tapped.
