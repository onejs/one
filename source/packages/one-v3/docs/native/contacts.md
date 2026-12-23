---
title: Contacts
description: Search, pick, create, and edit address book contacts
---

`One.Contacts` reads and writes the system address book: search by name,
let the user pick one contact, or create, update, and delete entries. The
picker hands over only the chosen contact and needs no address book
permission, so prefer it for one-time flows like inviting a friend; use
search and writes when your app manages contacts itself.

On iOS it uses `CNContactStore` from the Contacts framework and
`CNContactPickerViewController` from ContactsUI. On Android it uses the
Contacts Provider and the system contact picker; new contacts are stored
on the device rather than in an account. On web
the address book stays closed, but browsers with the Contact Picker API can
pick one contact from a user gesture.

## Usage

```tsx
import { One } from 'one'

const permission = await One.Contacts.requestPermission()
if (permission === 'authorized' || permission === 'limited') {
  const matches = await One.Contacts.search('Ada', 20)
  console.log(matches.map((contact) => contact.displayName))
}
```

Search needs address book permission, either full or limited to the
contacts the person shared. Results carry names, phone numbers, emails,
and postal addresses.

## How it works

Set `native.app.contacts.usage` before prebuild; it becomes
`NSContactsUsageDescription`. Without it, permission and read calls reject
with `E_CONTACTS_MANIFEST`. The status is `'notDetermined'`,
`'restricted'`, `'denied'`, `'authorized'`, or `'limited'`. Search and
writes run on a background queue.

`search` takes a nonempty name and a whole-number limit from 1 to 100
(default 100) and returns matches with an identifier, given, middle and family
names, phone and email string arrays, and structured postal addresses.
`displayName` is the full name as the device shows it, in the order the
contact's language uses.
`create` saves a new contact and returns its identifier. `update` edits
any combination of fields and returns the updated contact; omitted fields
keep their values, while supplied phone, email, and address arrays replace
their whole field, so an empty array clears one. Blank phone and email
entries are rejected, and a contact must keep at least one given or family
name when either name changes. `delete` removes a contact the app may
change. Ask the user before changing their contacts. Contact notes need
an Apple-granted entitlement and are not exposed.

`pickContact` presents the system picker from the visible screen and
resolves with the chosen contact in the search shape, or `undefined` on
cancel. It never asks for address book permission. Only one picker runs
at a time; a second call, or a missing presentation surface, rejects with
`E_CONTACTS_PICKER`. On web the browser picker returns the display name
as `givenName` and `displayName`, with empty middle and family names and identifier, since the
browser exposes neither separate name fields nor a stable id, and phone,
email, and address fields are requested only when supported. In browsers
without the picker API `pickContact` rejects. On web the other calls do
nothing: the status reads denied, searches return an empty list, `create`
and `update` reject, and `delete` resolves.

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "getPermissionStatus",
      "type": "() => ContactsPermissionStatus",
      "description": "The address book status, without prompting."
    },
    {
      "name": "requestPermission",
      "type": "() => Promise<ContactsPermissionStatus>",
      "description": "Ask for address book access."
    },
    {
      "name": "pickContact",
      "type": "() => Promise<ContactInfo | undefined>",
      "description": "Pick one contact. Needs no permission; undefined on cancel."
    },
    {
      "name": "search",
      "type": "(name: string, limit: number) => Promise<ContactInfo[]>",
      "description": "Match contacts by name. Limit defaults to 100."
    },
    {
      "name": "create",
      "type": "(input: ContactInput) => Promise<string>",
      "description": "Save a contact. Resolves with its identifier."
    },
    {
      "name": "update",
      "type": "(identifier: string, changes: ContactChanges) => Promise<ContactInfo>",
      "description": "Edit a contact. Resolves with the updated contact."
    },
    {
      "name": "delete",
      "type": "(identifier: string) => Promise<void>",
      "description": "Remove a contact the app may change."
    }
  ]}
/>

<PropsTable
  title="Contact"
  source="contacts/types.ts#ContactInfo"
  data={[
    {
      "name": "identifier",
      "type": "string",
      "description": "The stable id for update and delete."
    },
    {
      "name": "givenName",
      "type": "string",
      "description": "The first name."
    },
    {
      "name": "middleName",
      "type": "string",
      "description": "The middle name, empty when there is none."
    },
    {
      "name": "familyName",
      "type": "string",
      "description": "The last name."
    },
    {
      "name": "displayName",
      "type": "string",
      "description": "The full name as the device shows it."
    },
    {
      "name": "phoneNumbers",
      "type": "string[]",
      "description": "Phone numbers as plain strings."
    },
    {
      "name": "emailAddresses",
      "type": "string[]",
      "description": "Email addresses as plain strings."
    },
    {
      "name": "postalAddresses",
      "type": "ContactPostalAddress[]",
      "description": "Structured postal addresses."
    }
  ]}
/>

<PropsTable
  title="New contact"
  source="contacts/types.ts#ContactInput"
  data={[
    {
      "name": "givenName",
      "required": true,
      "type": "string",
      "description": "The first name."
    },
    {
      "name": "middleName",
      "type": "string",
      "description": "The middle name. Optional."
    },
    {
      "name": "familyName",
      "required": true,
      "type": "string",
      "description": "The last name."
    },
    {
      "name": "phoneNumbers",
      "required": true,
      "type": "string[]",
      "description": "Phone numbers to store."
    },
    {
      "name": "emailAddresses",
      "required": true,
      "type": "string[]",
      "description": "Email addresses to store."
    },
    {
      "name": "postalAddresses",
      "type": "ContactPostalAddressInput[]",
      "description": "Addresses to store. Optional."
    }
  ]}
/>

<PropsTable
  title="Contact changes"
  source="contacts/types.ts#ContactChanges"
  data={[
    {
      "name": "givenName",
      "type": "string",
      "description": "A new first name, or omit to keep it."
    },
    {
      "name": "middleName",
      "type": "string",
      "description": "A new middle name, or omit to keep it."
    },
    {
      "name": "familyName",
      "type": "string",
      "description": "A new last name, or omit to keep it."
    },
    {
      "name": "phoneNumbers",
      "type": "string[]",
      "description": "Replaces all numbers. Empty clears them."
    },
    {
      "name": "emailAddresses",
      "type": "string[]",
      "description": "Replaces all emails. Empty clears them."
    },
    {
      "name": "postalAddresses",
      "type": "ContactPostalAddressInput[]",
      "description": "Replaces all addresses. Empty clears them."
    }
  ]}
/>

<PropsTable
  title="Postal address"
  source="contacts/types.ts#ContactPostalAddress"
  data={[
    {
      "name": "label",
      "type": "string",
      "description": "The native label, such as home."
    },
    {
      "name": "street",
      "type": "string",
      "description": "The street lines."
    },
    {
      "name": "subLocality",
      "type": "string",
      "description": "The neighborhood or district."
    },
    {
      "name": "city",
      "type": "string",
      "description": "The city."
    },
    {
      "name": "subAdministrativeArea",
      "type": "string",
      "description": "The county."
    },
    {
      "name": "state",
      "type": "string",
      "description": "The state or province."
    },
    {
      "name": "postalCode",
      "type": "string",
      "description": "The postal code."
    },
    {
      "name": "country",
      "type": "string",
      "description": "The country name."
    },
    {
      "name": "isoCountryCode",
      "type": "string",
      "description": "The two-letter country code."
    }
  ]}
/>

<PropsTable
  title="Postal address input"
  source="contacts/types.ts#ContactPostalAddressInput"
  data={[
    {
      "name": "label",
      "type": "string",
      "description": "The label. Home when omitted on create."
    },
    {
      "name": "street",
      "type": "string",
      "description": "The street lines."
    },
    {
      "name": "subLocality",
      "type": "string",
      "description": "The neighborhood or district."
    },
    {
      "name": "city",
      "type": "string",
      "description": "The city."
    },
    {
      "name": "subAdministrativeArea",
      "type": "string",
      "description": "The county."
    },
    {
      "name": "state",
      "type": "string",
      "description": "The state or province."
    },
    {
      "name": "postalCode",
      "type": "string",
      "description": "The postal code."
    },
    {
      "name": "country",
      "type": "string",
      "description": "The country name."
    },
    {
      "name": "isoCountryCode",
      "type": "string",
      "description": "The two-letter country code."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Store | `CNContactStore` | Contacts Provider | None, picker only |
| Access | Full or limited | Read and write together | One pick at a time |
| Search | By name | By name | Empty list |
| Writes | Create, update, delete | Create, update, delete | Reject; `delete` resolves |
| Picker | No permission needed | Needs contacts access | Needs a user gesture |

## Limits and gotchas

- **Supplied arrays replace the whole field.** Update merges nothing:
  pass the full phone, email, or address list you want, or an empty array
  to clear one.
- **A contact must keep a name.** Changing the names to leave both blank
  rejects. Clear other fields instead of anonymizing the entry.
- **Addresses need one nonblank part.** An input with every part blank
  rejects with `E_CONTACTS_INPUT`.
- **The picker resolves `undefined` on cancel.** Treat a missing contact
  as a closed picker, not an error.
- **One picker at a time.** A second `pickContact` while one is open
  rejects with `E_CONTACTS_PICKER`.
- **Limited access hides the rest of the book.** With a limited grant,
  search returns only the shared contacts.

## Examples

### Invite someone from the address book

```tsx
import { useState } from 'react'
import { One } from 'one'

function InviteButton({ invite }: { invite: (phone: string) => void }) {
  const [name, setName] = useState('')

  async function pick() {
    const contact = await One.Contacts.pickContact()
    const phone = contact?.phoneNumbers[0]
    if (!contact || !phone) return
    setName(contact.displayName)
    invite(phone)
  }

  return (
    <>
      <button type="button" onClick={pick}>Invite a contact</button>
      {name ? <span>Inviting {name}</span> : null}
    </>
  )
}
```

The picker needs no permission prompt, so inviting takes one tap. A cancel
or a contact without a number changes nothing.

### Search and rename a contact

```tsx
import { One } from 'one'

async function fixSpelling(query: string, givenName: string) {
  const permission = await One.Contacts.requestPermission()
  if (permission !== 'authorized' && permission !== 'limited') return
  const [match] = await One.Contacts.search(query, 5)
  if (!match) return
  const updated = await One.Contacts.update(match.identifier, { givenName })
  console.log('Renamed to', updated.givenName, updated.familyName)
}
```

Only the changed field is passed; omitted fields keep their values. The
returned contact shows the new state without a second search.

### Save a new contact with an address

```tsx
import { One } from 'one'

async function saveFriend() {
  const identifier = await One.Contacts.create({
    givenName: 'Ada',
    familyName: 'Lovelace',
    phoneNumbers: ['+1 555-0100'],
    emailAddresses: [],
    postalAddresses: [
      {
        label: 'home',
        street: '12 Analytical Way',
        city: 'London',
        postalCode: 'E1 6AN',
        country: 'United Kingdom',
        isoCountryCode: 'GB',
      },
    ],
  })
  console.log('Saved contact', identifier)
}
```

Phone and email arrays are required even when empty; addresses stay
optional. The resolved identifier is the handle for later updates.
