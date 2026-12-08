---
title: Native events
description: Native-to-JS subscriptions from Swift and Kotlin sources
---

A method that returns nothing and whose only parameter is a callback is a
subscription, not a call. Calling it from JavaScript returns an unsubscribe
function, and each time native calls the callback the listener receives the
decoded values.

```swift
@MainActor final class Clock: PeachModule {
  init() {}

  private var tick: ((Double) -> Void)?
  func onTick(_ callback: @escaping (Double) -> Void) {
    tick = callback
  }
}
```

```kotlin
object Clock : OneModule {
    private var tick: ((Double) -> Unit)? = null
    fun onTick(callback: (Double) -> Unit) {
        tick = callback
    }
}
```

```tsx
import { Clock } from './native/Clock.swift'

const unsubscribe = Clock.onTick((at) => {
  console.log('tick', at)
})
unsubscribe()
```

The callback must not be optional and must return `Void` or `Unit`. It may
take any number of parameters, and each decodes by the same rules as a
method argument, so [structs, enums, `Date` and `Data`](native-source-payloads.md)
arrive revived. Passing anything but a function throws before the call
leaves JavaScript.

The returned function removes the JavaScript listener; call it when the
component unmounts. It does not reach native: each subscription calls the
native method again, and native keeps whatever closure it stored. Calling
that closure after every listener has unsubscribed delivers to no one, and
a closure native never releases stays alive.
