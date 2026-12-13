---
title: Background Tasks
description: Schedule refresh and processing work the OS runs behind your app
---

`One.BackgroundTasks` schedules work iOS runs while your app is not in
front: short refresh jobs that fetch content for the next launch, and
longer processing jobs for maintenance that can wait for a network or a
charger. The system decides when a submitted job runs; a submission is not
a timer. For CPU work while the app is open, see
[Background work](background-computation.md).

On iOS jobs run through `BGTaskScheduler`, and a background launch reaches
the handlers you define in the native setup file. On Android each
identifier is a persisted `JobScheduler` job, read from the same
`native.app.ios.backgroundTasks` lists. A run reaches your handlers while
the app's process is alive, including after it leaves the screen. In a
process that was stopped, the job starts JavaScript without opening a
window, as a background launch does on iOS; until the app opens, the
handler can use `fetch`, storage, BackgroundTasks and FileSystem, and other
One services reject. On web every call
checks its arguments and then does nothing.

## Usage

```ts fileName=one.config.ts
import type { OneProjectOptions } from 'one'

export default {
  setupFile: { native: './background-setup.ts' },
  native: {
    app: {
      ios: {
        bundleId: 'com.example.myapp',
        backgroundTasks: {
          refresh: ['com.example.myapp.refresh'],
          processing: ['com.example.myapp.maintenance'],
        },
      },
    },
  },
} satisfies OneProjectOptions
```

Declare each identifier once, as refresh or processing. Prebuild writes them
into `BGTaskSchedulerPermittedIdentifiers` and turns on the matching
background modes (`fetch`, `processing`).

```ts fileName=background-setup.ts
import { One } from 'one'

One.BackgroundTasks.defineTask('com.example.myapp.refresh', async ({ signal }) => {
  const response = await fetch('https://example.com/feed', { signal })
  await response.text()
})
```

Define every handler at module scope in the native setup file, which runs
when a background launch starts JavaScript without opening a window. The
handler runs once per launch: resolving reports success to the system, and
throwing reports failure.

```tsx
import { One } from 'one'

await One.BackgroundTasks.submit('com.example.myapp.refresh', {
  earliestBeginDateMs: Date.now() + 15 * 60_000,
})
await One.BackgroundTasks.submit('com.example.myapp.maintenance', {
  requiresNetworkConnectivity: true,
  requiresExternalPower: true,
})
const pending = await One.BackgroundTasks.getPending()
One.BackgroundTasks.cancel('com.example.myapp.refresh')
```

Submit from the foreground after defining the handlers. Submitting an
identifier again replaces its pending request.

## How it works

Refresh jobs are short fetches; processing jobs are longer work that can
wait for connectivity, external power, or both. Those requirements apply
only to processing jobs: a refresh submission that sets them rejects.
`earliestBeginDateMs` is the earliest start as a Unix timestamp in
milliseconds. An identifier the build did not declare, or requirements on a
refresh job, rejects with `E_BACKGROUND_TASK_INPUT`; a scheduler failure
rejects with `E_BACKGROUND_TASK_SUBMIT`. iOS may delay or skip a run depending on
system conditions and how the app is used.

When iOS launches a job, One calls its handler with the execution id,
identifier, kind, and an abort signal. Check the signal while you work:
when iOS expires the task the signal aborts and One reports failure. A
launch for an identifier with no handler reports failure at once.
`defineTask` throws for an identifier that already has a handler, and
returns a remover that is safe to call twice. For recurring work, submit
the next run from the handler or from the foreground.

## API reference

<PropsTable
  title="Methods"
  data={[
    {
      "name": "defineTask",
      "type": "(identifier: string, handler: BackgroundTaskHandler) => () => void",
      "description": "Register a handler. Returns an idempotent remover."
    },
    {
      "name": "submit",
      "type": "(identifier: string, options: { earliestBeginDateMs?: number; requiresNetworkConnectivity?: boolean; requiresExternalPower?: boolean }) => Promise<void>",
      "description": "Schedule a job, replacing any pending one."
    },
    {
      "name": "getPending",
      "type": "() => Promise<PendingBackgroundTask[]>",
      "description": "The scheduled requests the system still holds."
    },
    {
      "name": "cancel",
      "type": "(identifier: string) => void",
      "description": "Drop the pending request for an identifier."
    }
  ]}
/>

<PropsTable
  title="Invocation"
  source="background-tasks/contracts.ts#BackgroundTaskInvocation"
  data={[
    {
      "name": "executionId",
      "type": "string",
      "description": "This launch's id, unique per run."
    },
    {
      "name": "identifier",
      "type": "string",
      "description": "The submitted identifier."
    },
    {
      "name": "kind",
      "type": "BackgroundTaskKind",
      "description": "Refresh or processing."
    }
  ]}
/>

<PropsTable
  title="Pending task"
  source="background-tasks/contracts.ts#PendingBackgroundTask"
  data={[
    {
      "name": "identifier",
      "type": "string",
      "description": "The submitted identifier."
    },
    {
      "name": "kind",
      "type": "BackgroundTaskKind",
      "description": "Refresh or processing."
    },
    {
      "name": "earliestBeginDateMs",
      "type": "number",
      "description": "Earliest start, when one was set."
    },
    {
      "name": "requiresNetworkConnectivity",
      "type": "boolean",
      "description": "Whether it waits for connectivity."
    },
    {
      "name": "requiresExternalPower",
      "type": "boolean",
      "description": "Whether it waits for charging."
    }
  ]}
/>

The handler also receives `signal: AbortSignal` alongside the invocation
fields. It aborts when the system expires the launch.

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Scheduler | `BGTaskScheduler` | `JobScheduler` | None |
| Launch | Setup file handlers | Setup file handlers | Never |
| Calls | Schedule and run | Schedule and run | Check arguments, do nothing |

## Limits and gotchas

- **Background work is not a timer.** The OS picks the time or skips the
  run. Never depend on exact delivery.
- **Handlers live in the setup file.** A background launch starts
  JavaScript without a window, so handlers registered in a component
  effect do not exist there. Define them at module scope.
- **One definition per identifier.** Defining the same identifier twice
  throws. The remover lets a test or teardown release one.
- **Refresh takes no requirements.** Network and charging options belong
  to processing jobs; a refresh carrying them rejects.
- **Resubmit for recurring work.** Each submit schedules one run. Chain
  the next submit from the handler or the foreground app.
- **Stop on expiry.** When the signal aborts, stop work and let the handler
  settle so the system gets its completion report.
- **Test on a device.** The simulator's scheduler is unavailable, so
  `submit` rejects there with `E_BACKGROUND_TASK_SUBMIT`.

## Examples

### Refresh a feed in the background

```ts fileName=background-setup.ts
import { One } from 'one'

One.BackgroundTasks.defineTask('com.example.myapp.refresh', async ({ signal }) => {
  const response = await fetch('https://example.com/feed', { signal })
  const text = await response.text()
  await One.FileSystem.writeFile(`${One.FileSystem.getDirectories().cache}/feed.json`, text)
  await One.BackgroundTasks.submit('com.example.myapp.refresh', {
    earliestBeginDateMs: Date.now() + 6 * 3_600_000,
  })
})
```

The handler saves the feed where the next launch reads it, then schedules
the following run while it still has time. Passing the signal to `fetch`
cancels a slow request on expiry.

### Run maintenance on power

```tsx
import { One } from 'one'

async function scheduleMaintenance() {
  await One.BackgroundTasks.submit('com.example.myapp.maintenance', {
    requiresNetworkConnectivity: true,
    requiresExternalPower: true,
  })
  const pending = await One.BackgroundTasks.getPending()
  return pending.some((task) => task.identifier === 'com.example.myapp.maintenance')
}
```

The requirements keep heavy work for when the device is charging and
online. Reading the pending list back confirms the request was accepted.

### Define one handler per file

```ts fileName=background-setup.ts
import { One } from 'one'
import { refreshFeed } from './tasks/refresh-feed'
import { runMaintenance } from './tasks/maintenance'

const stopRefresh = One.BackgroundTasks.defineTask('com.example.myapp.refresh', refreshFeed)
const stopMaintenance = One.BackgroundTasks.defineTask(
  'com.example.myapp.maintenance',
  runMaintenance
)

export function teardownBackgroundTasks() {
  stopRefresh()
  stopMaintenance()
}
```

Each identifier has exactly one handler, so the setup file stays a flat
list of definitions. The removers release them in tests without touching
the scheduler.
