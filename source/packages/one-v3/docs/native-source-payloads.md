---
title: Native payload types
description: Structs, enums, Date and Data across the Swift and Kotlin boundary
---

Method arguments, results, view props and callback arguments cross as JSON,
and four richer shapes cross with them:

- A Swift `Codable` struct or a Kotlin `data class` crosses as an object.
- A Swift enum crosses as its raw value: the case name for a `String` enum,
  the case's position from 0 for an `Int` enum. A Kotlin `enum class`
  crosses as the entry's name.
- A `Date` crosses as an ISO string and arrives as a `Date`.
- Swift `Data` or Kotlin `ByteArray` crosses as base64 and arrives as a
  `Uint8Array`.

```swift
struct Point: Codable {
  var x: Double
  var y: Double
  var label: String? = nil
}

enum Direction: String, Codable {
  case north
  case south
}

@MainActor final class Atlas: PeachModule {
  init() {}

  func pin(_ point: Point) -> Point { point }
  func heading(_ direction: Direction) -> Direction { direction }
  func at(_ when: Date) -> Date { when }
}
```

```kotlin
import dev.onejs.one.source.OneModule
import java.util.Date

data class Point(val x: Double, val y: Double, val label: String? = null)

enum class Direction {
    NORTH,
    SOUTH
}

object Atlas : OneModule {
    fun pin(point: Point): Point = point
    fun at(time: Date): Date = time
    fun blob(data: ByteArray): ByteArray = data
}
```

```tsx
import { Atlas, type Point } from './native/Atlas.swift'

const point: Point = { x: 1, y: 2 }
await Atlas.pin(point)
await Atlas.at(new Date())
```

A struct field with a default is optional in TypeScript, and the default
fills in when the key is missing. A Swift `T?` field without a default is
still a required key, whose value may be `null`. Structs nest, including
inside arrays and maps.

Each struct and enum is declared at the top level of the file that uses it
and is not `private`. A Swift struct or enum declares `Codable` in its own
declaration, and a Swift enum lists its cases without raw values or
associated values. A Kotlin `data class` declares each field with `val` or
`var`. A type that breaks a rule fails with the file and line that
declares it.

Pass a real `Date` and a real `Uint8Array`: anything else throws before the
call leaves JavaScript. Results revive the same way, so JavaScript receives
a `Date` or a `Uint8Array`, never the string that crossed.
