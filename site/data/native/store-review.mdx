---
title: Store Review
description: Ask the store to show the rating prompt at a good moment
---

`One.StoreReview.requestReview` asks the App Store to consider showing
the system rating prompt. Call it after a meaningful milestone, such as a
completed task, at a moment that does not interrupt. It takes no arguments
and needs no configuration.

On iOS it calls StoreKit's review request in the active window scene. On
Android it launches Google Play's in-app review flow, and rejects with
`E_STORE_REVIEW` when Play is unavailable. On web it does nothing. On macOS
it rejects. Linux has no implementation: `One.StoreReview` is missing there.

## Usage

```tsx
import { One } from 'one'

async function afterTaskCompleted() {
  await One.StoreReview.requestReview()
}
```

That is the whole integration; the store decides the rest.

## How it works

The promise resolves when the request reaches the store. It never
reports whether the prompt appeared, was dismissed, or received a
rating. iOS decides whether to show it under its frequency rules:
development builds always show it, TestFlight builds never do, and App
Store builds follow the rules. A request without an active window scene
rejects.

## API reference

<PropsTable
  title="Methods"
  source="specs/OneStoreReview.nitro.ts#OneStoreReview"
  data={[
    {
      "name": "requestReview",
      "type": "() => Promise<void>",
      "description": "Ask the store to consider the rating prompt."
    }
  ]}
/>

## Platform differences

| | iOS | Web | macOS |
| --- | --- | --- | --- |
| Engine | StoreKit | None | None |
| Shows | When StoreKit decides | Never | Rejects |
| Testing | Development builds | | |

## Limits and gotchas

- **Never wire it to a button.** The store may show nothing, which
  makes a dead Rate Us button. Call it after milestones, unprompted.
- **The result is unknowable.** Shown, dismissed, or rated: the API
  reports none of it, by Apple's design.
- **The store limits frequency.** Calling
  after every task wastes the budget; pick rare, happy moments.
- **TestFlight stays quiet.** iOS never shows the prompt there, so
  prove the call path on development builds and devices.

## Examples

### Ask after a first success

```tsx
import { One } from 'one'

async function onFirstExport(success: boolean, asked: boolean) {
  if (!success || asked) return true
  try {
    await One.StoreReview.requestReview()
  } catch {
    // no scene or no store; skip quietly
  }
  return true
}
```

The flag keeps it to one ask per install, after a real success. A
rejection is ignored instead of breaking the flow.

### Ask on a usage milestone

```tsx
import { One } from 'one'

async function onTenthLaunch(launches: number, asked: boolean) {
  if (launches < 10 || asked) return asked
  await One.StoreReview.requestReview()
  return true
}
```

Waiting for the tenth launch keeps the ask away from onboarding.
