---
title: iOS Store Views
description: StoreKit ProductView, StoreView, and SubscriptionStoreView under one/ios
---

StoreKit's merchandising views under `one/ios`: `ProductView` for one
product, `StoreView` for a list, and `SubscriptionStoreView` for a
subscription group. StoreKit loads each product from the App Store, draws
its name, price, and buy button, and runs the purchase sheet on tap.

Product identifiers come from App Store Connect, or from a StoreKit
configuration file while you develop. A product that does not load shows
StoreKit's own unavailable state. To list products, buy them, and read
entitlements from code, use [Purchases](purchases.md). These views are
iOS only.

## Usage

```tsx
import { iOS } from 'one/ios'

function Store() {
  return (
    <>
      <iOS.ProductView id="com.example.coins.100" />
      <iOS.SubscriptionStoreView groupID="21482456" style={{ height: 420 }} />
    </>
  )
}
```

## How it works

The views use `ProductView(id:prefersPromotionalIcon:)`,
`StoreView(ids:prefersPromotionalIcon:)`, and the `SubscriptionStoreView`
`groupID:visibleRelationships:` and `productIDs:` initializers. The
overloads that take `StoreKit.Product` values, icon builders, or marketing
content are not available; pass product identifiers.

## ProductView

One product with its icon, name, description, and buy button.

```tsx
import { iOS } from 'one/ios'

function Coins() {
  return <iOS.ProductView id="com.example.coins.100" prefersPromotionalIcon />
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#ProductViewProps"
  data={[
    {
      "name": "id",
      "required": true,
      "type": "string",
      "description": "The product identifier."
    },
    {
      "name": "prefersPromotionalIcon",
      "type": "boolean",
      "default": "false",
      "description": "Uses the promotional image from App Store Connect as the icon."
    }
  ]}
/>

## StoreView

A list of products, each drawn as a `ProductView`.

```tsx
import { iOS } from 'one/ios'

function CoinStore() {
  return <iOS.StoreView ids={['com.example.coins.100', 'com.example.coins.500']} />
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#StoreViewProps"
  data={[
    {
      "name": "ids",
      "required": true,
      "type": "readonly string[]",
      "description": "The product identifiers, in display order."
    },
    {
      "name": "prefersPromotionalIcon",
      "type": "boolean",
      "default": "false",
      "description": "Uses each promotional image as its icon."
    }
  ]}
/>

## SubscriptionStoreView

The subscription store for one group of auto-renewable subscriptions. Pass
exactly one of `groupID` and `productIDs`; both or neither throws.
`visibleRelationships` applies only with `groupID` and throws with
`productIDs`. Give it a height: it fills the box its `style` gives it.

```tsx
import { iOS } from 'one/ios'

function Subscribe() {
  return (
    <iOS.SubscriptionStoreView
      groupID="21482456"
      visibleRelationships="all"
      style={{ height: 420 }}
    />
  )
}
```

<PropsTable
  title="Props"
  source="generated/controlTypes.ts#SubscriptionStoreViewProps"
  data={[
    {
      "name": "groupID",
      "type": "string",
      "description": "The subscription group identifier."
    },
    {
      "name": "visibleRelationships",
      "type": "\"current\" | \"downgrade\" | \"crossgrade\" | \"upgrade\" | \"all\"",
      "default": "\"all\"",
      "description": "Which plans to show relative to the current one. Only with groupID; it throws with productIDs."
    },
    {
      "name": "productIDs",
      "type": "readonly string[]",
      "description": "The subscription product identifiers to show."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Renders | StoreKit views | Throws | Throws |
| Catalog | App Store | None | None |
| Purchase | System sheet | None | None |

## Limits and gotchas

- **One subscription source.** Exactly one of `groupID` and `productIDs`,
  and `visibleRelationships` only with `groupID`.
- **Develop with a config file.** Xcode's local StoreKit configuration
  exercises catalog rendering on the simulator without an account or real
  payment. That test catalog does not establish App Store availability,
  purchases, subscription eligibility, or entitlements for a signed app.
