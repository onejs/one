---
title: App Intents
description: Expose fixed iOS actions to Shortcuts
---

`One.AppIntents` exposes actions to Apple's Shortcuts app. Each action takes
an optional string and returns a string. Declare the actions in config, then
define their handlers in the native setup file, so a Shortcuts run that
starts the app from cold can reach them.

The iOS build generates a Swift `AppIntent` for each action, with its
shortcut phrases, and trains those phrases for Siri. Intents that need more
than a string can be [written in Swift](#swift-intents). Packaged iOS builds
require a JavaScript root layout and
a One runtime with headless support. If the build reports that your runtime
lacks headless support, upgrade One and rebuild the app.

On Android and web `defineAction` checks its arguments and
returns a remover that does nothing; no system action is registered.

## Usage

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  setupFile: { native: './app-intents-setup.ts' },
  app: { name: 'MyApp' },
  native: {
    app: {
      ios: {
        bundleId: 'com.example.myapp',
        appIntents: {
          actions: [
            {
              id: 'com.example.myapp.echo',
              title: 'Echo Text',
              textParameterTitle: 'Text',
              shortcutPhrase: 'Echo text in {app}',
            },
          ],
        },
      },
    },
  },
} satisfies OneProjectOptions
```

IDs and titles must be nonempty, and IDs unique. Each phrase must contain
`{app}`, which becomes the app's name; Apple requires the name in every
shortcut phrase. An action without `shortcutPhrase` is still an action in
the Shortcuts app; it has no spoken phrase and no tile. Without
`textParameterTitle` the action takes no input and the handler receives
null. Each action also takes an optional `description`, extra
`shortcutPhrases`, a `systemImageName` for its tile (default `bolt.fill`),
and `openAppWhenRun` to bring the app forward.

```ts fileName=app-intents-setup.ts
import { One } from 'one'

One.AppIntents.defineAction('com.example.myapp.echo', async (text) => {
  return text ?? ''
})
```

The handler returns a string or a promise of one. `defineAction` returns a
remover that is safe to call twice; normally the registration lives as long
as the app.

## How it works

By default, a shortcut can start JavaScript without opening a window.
Set `openAppWhenRun: true` to bring the app forward. The handler can run
before React mounts, so save any requested destination in application
state and let the UI read it when ready. Opening the app after a headless
launch reuses the running JavaScript environment.

`defineAction` throws for an identifier the build did not declare. One
delivers each invocation at most once. If the handler hasn't registered
yet, One holds the request in memory until registration or timeout.

A missing, throwing, or stalled handler fails the Shortcuts run. Native
gives each invocation 20 seconds, startup included, and reports a timeout
past that; a thrown error or a non-string result reports a handler error.
App entities and typed parameters are outside `defineAction`; write those
intents in Swift.

## Swift intents

An app can define its own `AppIntent`, `AppEntity`, `EntityQuery` and
`AppShortcutsProvider` types in Swift. Put them in a Swift package of the
app, which is a directory holding a `Package.swift`, and list that
directory:

```ts fileName=one.config.ts
appIntents: {
  swiftPackages: ['./native/MyIntents'],
},
```

```swift fileName=native/MyIntents/OpenPlace.swift
import AppIntents

struct Place: AppEntity {
  static let typeDisplayRepresentation: TypeDisplayRepresentation = "Place"
  static let defaultQuery = Places()
  let id: String
  let name: String
  var displayRepresentation: DisplayRepresentation {
    DisplayRepresentation(title: "\(name)")
  }
}

struct Places: EnumerableEntityQuery {
  func entities(for identifiers: [String]) async throws -> [Place] {
    try await allEntities().filter { identifiers.contains($0.id) }
  }
  func allEntities() async throws -> [Place] {
    [Place(id: "harbor", name: "Harbor")]
  }
}

struct OpenPlace: AppIntent {
  static let title: LocalizedStringResource = "Open Place"
  @Parameter(title: "Place") var place: Place
  func perform() async throws -> some IntentResult & ReturnsValue<String> {
    .result(value: place.name)
  }
}
```

The package compiles as its own module, the same one a JavaScript import of
its Swift files uses, and links into the app executable. The build reads
the module's intents, entities and queries into the app's
`Metadata.appintents` beside the generated actions, then trains every
shortcut phrase. One reads nothing else from the package: what an entity
stores and how a query finds it stay in your Swift.

iOS reads one `AppShortcutsProvider` per app. One generates a provider for
the phrases in `actions` unless a listed package declares its own. Then
yours is the only one, and it owns every App Shortcut:

```swift fileName=native/MyIntents/Shortcuts.swift
import AppIntents

struct MyShortcuts: AppShortcutsProvider {
  static var appShortcuts: [AppShortcut] {
    AppShortcut(
      intent: OpenPlace(),
      phrases: ["Open \(\.$place) in \(.applicationName)"],
      shortTitle: "Open Place",
      systemImageName: "mappin"
    )
  }
}
```

The generated intents live in the app's main module, where your provider
cannot name them. So with your own provider, an action in `actions` that
still declares `shortcutPhrase` or `shortcutPhrases` stops the build
instead of losing the phrase; without phrases it stays available in the
Shortcuts app. A second provider in the listed packages also stops the
build.

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "defineAction",
      "type": "(identifier: string, handler: AppIntentHandler) => () => void",
      "description": "Handle an action. Returns an idempotent remover."
    }
  ]}
/>

The handler is `(text: string | null) => string | Promise<string>`.

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Actions | Shortcuts app | None | None |
| Declare | At build | Ignored | Ignored |
| Swift intents | Listed packages | Ignored | Ignored |
| Handler | Setup file | Never called | Never called |
| Timeout | 20 seconds | Never runs | Never runs |

## Limits and gotchas

- **Handlers live in the setup file.** A headless launch doesn't mount
  React, so a handler registered only in a component may never run.
- **Strings in, strings out.** One optional text parameter, one string
  result. Anything richer must be serialized into those.
- **Twenty seconds in total.** Startup counts against the limit. A timeout
  ends the Shortcuts request. JavaScript already running can still produce
  side effects, and One ignores its late result.
- **Duplicates throw.** Defining the same identifier twice throws. Remove
  the first definition before defining it again.
- **Discovery needs a rebuild.** Rebuild and reinstall the app after
  changing action definitions or Swift intents. An over-the-air update can
  change handlers for existing actions but cannot add new actions to
  Shortcuts.
- **One shortcuts provider.** Your own `AppShortcutsProvider` replaces the
  generated one. Generated actions cannot have phrases beside it.
- **Swift intent packages link into the app.** A listed package cannot be
  one that loads later as a deferred framework; the system looks up an
  intent's type in the app executable.
- **Headless launches defer update trials.** A headless launch uses a
  previously confirmed update or the embedded app. A staged update can
  start on a foreground cold launch or a foreground `One.Updates.reload()`.
  The first rendered route confirms it.

## Examples

### Summarize text from Shortcuts

```ts fileName=app-intents-setup.ts
import { One } from 'one'

function firstSentence(text: string) {
  const end = text.search(/[.!?]\s/)
  return end === -1 ? text : text.slice(0, end + 1)
}

One.AppIntents.defineAction('com.example.myapp.summarize', async (text) => {
  if (!text) return 'No text provided.'
  return firstSentence(text)
})
```

The null branch covers an action declared without a text parameter.

### Look up a note by title

```ts fileName=app-intents-setup.ts
import { One } from 'one'

const NOTES: Record<string, string> = {
  standup: 'Standup is at 9:30 in room 4.',
}

One.AppIntents.defineAction('com.example.myapp.note', async (text) => {
  const key = text?.trim().toLowerCase() ?? ''
  return NOTES[key] ?? `No note for "${text ?? ''}".`
})
```

A missing key returns a message instead of throwing, so the Shortcuts run
succeeds and shows it.
