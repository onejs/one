---
title: "Purchases"
description: "Sell in-app products and subscriptions with StoreKit 2 on iOS."
---

`One.Purchases` sells in-app products and subscriptions through StoreKit 2 on iOS and Google Play Billing on Android. It loads products with localized prices, shows the system purchase sheet, reports verified transactions, hears renewals and refunds, and finishes transactions once you have delivered what was bought.

On web, `getProducts` resolves an empty list, listeners never fire, and every other call rejects. On macOS every call rejects and `addTransactionListener` throws. On Android, calls reject when the device has no Google Play services, as on most emulators. Linux has no implementation: `One.Purchases` is missing there.

To show Apple's own product and subscription views, use [iOS Store Views](ios-store.md). Both use the same StoreKit 2 transactions.

## Usage

Set up products in App Store Connect, or use a local StoreKit configuration file while developing.

```tsx fileName=components/UpgradeButton.tsx
import { One } from 'one'
import * as UI from 'one/ui'
import { useEffect, useState } from 'react'

const premiumId = 'com.example.app.premium'

export function UpgradeButton({ onUnlocked }: { onUnlocked: () => void }) {
  const [price, setPrice] = useState<string | null>(null)

  useEffect(() => {
    void One.Purchases.getProducts([premiumId]).then(([product]) => {
      setPrice(product?.displayPrice ?? null)
    })
  }, [])

  if (!price) return null

  return (
    <UI.Button
      onClick={async () => {
        const result = await One.Purchases.purchase(premiumId)
        if (result.status !== 'purchased' || !result.transaction) return
        onUnlocked()
        await One.Purchases.finishTransaction(result.transaction.id)
      }}
    >
      Unlock for {price}
    </UI.Button>
  )
}
```

The button shows the price StoreKit returns, already formatted for the
person's store and currency, and finishes the transaction only after the
unlock is delivered.

## How it works

**Products.** `getProducts` asks the App Store for up to 100 product IDs and
returns the ones it found, in the order you asked. IDs it does not know are
left out rather than failing the call, so a typo shows up as a missing
product.

**Purchasing.** `purchase` looks the product up again and opens Apple's
purchase sheet, which handles sign in, payment, and Face ID. It resolves
`purchased` with a transaction, `cancelled` when people back out, or
`pending` when the purchase waits on something outside the app, such as
Ask to Buy approval from a parent.

**Verification.** StoreKit signs every transaction and checks the signature
on the device. One only hands you transactions that pass that check;
a purchase that fails it rejects with `E_PURCHASE_UNVERIFIED`. Each
transaction also carries its signed form as `jws`, which your server can
verify with Apple before it grants anything stored on the server.

**Finishing.** A transaction stays unfinished until you call
`finishTransaction`. StoreKit keeps offering unfinished transactions, in
`getUnfinishedTransactions` and to listeners at launch, so a crash between
payment and delivery never loses a purchase. Finish only after you have
delivered.

**Consumables.** Google Play has no consumable type: it reports every
one-time product as `nonConsumable` and lets each be bought once until the
app consumes it. Finish a consumable with
`finishTransaction(id, { consume: true })`, which consumes it on Android so
it can be bought again and drops it from entitlements. A purchase an earlier
finish only acknowledged can still be consumed this way. iOS ignores
`consume`, because StoreKit already knows which products are consumables.

**Updates.** `addTransactionListener` hears transactions that arrive outside
a `purchase` call: approved Ask to Buy requests, subscription renewals,
purchases made on another device, and refunds. All listeners share one
StoreKit stream, which stops when the last listener is removed. An update
that fails verification arrives with status `unverified`, an error message,
and no transaction.

**Entitlements.** `getCurrentEntitlements` returns the latest transaction for
each non-consumable people own, each active subscription, and each
non-renewing subscription. Refunded purchases and consumables never appear
there.

**Restoring.** `sync` asks the App Store to bring this device up to date
with the account's purchase history. It may ask people to sign in, so call
it only from a Restore Purchases button.

## API reference

| Function | Resolves |
| --- | --- |
| `getProducts(ids)` | The products found, in order |
| `purchase(id, accountToken?)` | The purchase result |
| `getCurrentEntitlements()` | Owned and active transactions |
| `getUnfinishedTransactions()` | Transactions not yet finished |
| `finishTransaction(id, { consume? })` | When the store has finished it |
| `addTransactionListener(onUpdate)` | A function that removes it, at once |
| `sync()` | `{ status }`, `synced` or `cancelled` |
| `showManageSubscriptions()` | When the system subscription sheet closes |

`accountToken` is an optional UUID that StoreKit stores with the purchase
and returns in its signed form, so your server can match it to an account.

<PropsTable
  title="PurchaseProduct"
  source="specs/OnePurchases.nitro.ts#PurchaseProduct"
  data={[
    {
      "name": "id",
      "type": "string",
      "description": "The product ID from App Store Connect."
    },
    {
      "name": "type",
      "type": "PurchaseProductType",
      "description": "consumable, nonConsumable, nonRenewable, autoRenewable, or other."
    },
    {
      "name": "displayName",
      "type": "string",
      "description": "The localized name."
    },
    {
      "name": "description",
      "type": "string",
      "description": "The localized description."
    },
    {
      "name": "displayPrice",
      "type": "string",
      "description": "The price, formatted for the store."
    },
    {
      "name": "currencyCode",
      "type": "string",
      "description": "The ISO currency code, when known."
    },
    {
      "name": "introPrice",
      "type": "string",
      "description": "The introductory offer price, when eligible."
    }
  ]}
/>

<PropsTable
  title="PurchaseTransaction"
  source="specs/OnePurchases.nitro.ts#PurchaseTransaction"
  data={[
    {
      "name": "id",
      "type": "string",
      "description": "The transaction ID, as a decimal string."
    },
    {
      "name": "originalId",
      "type": "string",
      "description": "The first transaction of a subscription or restore."
    },
    {
      "name": "productId",
      "type": "string",
      "description": "Which product was bought."
    },
    {
      "name": "productType",
      "type": "PurchaseProductType",
      "description": "The product type."
    },
    {
      "name": "purchaseDateMs",
      "type": "number",
      "description": "When it was bought, in Unix milliseconds."
    },
    {
      "name": "expirationDateMs",
      "type": "number",
      "description": "When a subscription period ends."
    },
    {
      "name": "revocationDateMs",
      "type": "number",
      "description": "When Apple refunded or revoked it."
    },
    {
      "name": "jws",
      "type": "string",
      "description": "The signed transaction for server checks."
    }
  ]}
/>

Transaction IDs are strings because StoreKit uses 64-bit numbers, which
JavaScript numbers cannot always hold exactly.

| Code | Means |
| --- | --- |
| E_PURCHASE_INPUT | Bad IDs or a token that is not a UUID |
| E_PURCHASE_PRODUCTS | The App Store request failed |
| E_PURCHASE_PRODUCT | The product to buy was not found |
| E_PURCHASE_INACTIVE | The app was not in front |
| E_PURCHASE_FAILED | The purchase failed |
| E_PURCHASE_UNVERIFIED | A transaction failed verification |
| E_PURCHASE_NOT_UNFINISHED | No unfinished transaction has that ID |
| E_PURCHASE_CONNECTION | The store could not be reached |
| E_PURCHASE_SYNC | The restore failed |

A store that could not be reached throws `One.Purchases.ConnectionError`, so
you can offer a retry. Every other failure is a `One.Error` with one of these
codes. See [errors](../native.md#errors).

## Platform differences

| | iOS | Web | macOS |
| --- | --- | --- | --- |
| Store | StoreKit 2 | None | None |
| `getProducts` | From App Store Connect | Empty list | Rejects |
| Listener | StoreKit transaction stream | Never called | Throws |
| Other calls | Work | Reject | Reject |

## Limits and gotchas

- **Listen from launch.** Add the transaction listener when the app starts,
  not on the store screen, so renewals and approved requests are delivered
  while people are elsewhere in the app.
- **Deliver once.** The same transaction can reach you from `purchase`,
  the listener, and `getUnfinishedTransactions`. Record delivery by
  transaction ID so a second sighting does nothing.
- **Pending is not a failure.** A `pending` result has no transaction. The
  approved purchase arrives later through the listener, possibly after a
  relaunch.
- **Consumables need your own records.** Entitlements leave them out, so
  keep the balance yourself and finish each consumable with
  `{ consume: true }` once it is credited.
- **One bad entitlement fails the read.** If any current entitlement fails
  verification, `getCurrentEntitlements` rejects with
  `E_PURCHASE_UNVERIFIED` instead of returning the rest.
- **Buy from the foreground.** `purchase` checks that the app is active
  before it opens the sheet, and rejects with `E_PURCHASE_INACTIVE`
  otherwise.
- **Test with a StoreKit configuration.** Simulators and development builds
  can buy local products for free. Apple's
  [StoreKit testing guide](https://developer.apple.com/documentation/xcode/setting-up-storekit-testing-in-xcode)
  covers setting one up.

## Examples

### Deliver every transaction from one place

```tsx
import { One } from 'one'

type Transaction = { id: string; productId: string; jws: string }

const delivering = new Set<string>()

async function deliver(transaction: Transaction, grant: (transaction: Transaction) => Promise<void>) {
  if (delivering.has(transaction.id)) return
  delivering.add(transaction.id)
  try {
    await grant(transaction)
    await One.Purchases.finishTransaction(transaction.id)
  } finally {
    delivering.delete(transaction.id)
  }
}

export async function startStore(grant: (transaction: Transaction) => Promise<void>) {
  const remove = One.Purchases.addTransactionListener((update) => {
    if (update.transaction) deliver(update.transaction, grant)
  })
  for (const transaction of await One.Purchases.getUnfinishedTransactions()) {
    await deliver(transaction, grant)
  }
  return remove
}
```

Call `startStore` once at launch and route `purchase` results through the
same `deliver`. `grant` should check `jws` with your server and record the
transaction ID, so a transaction seen twice is granted once.

### Restore purchases

```tsx
import { One } from 'one'

async function restore(
  unlock: (productIds: string[]) => void,
  onEmpty: () => void,
  onOffline: () => void,
) {
  try {
    const { status } = await One.Purchases.sync()
    if (status === 'cancelled') return
    const owned = await One.Purchases.getCurrentEntitlements()
    unlock(owned.map((transaction) => transaction.productId))
    if (owned.length === 0) onEmpty()
  } catch (error) {
    if (!(error instanceof One.Purchases.ConnectionError)) throw error
    onOffline()
  }
}
```

`sync` resolves `cancelled` when people close the sign in, so the function
stops quietly. Without a connection it calls `onOffline`. Reading entitlements afterward picks up purchases made on other
devices.
