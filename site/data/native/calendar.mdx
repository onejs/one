---
title: Calendar
description: Read and write native calendar events and reminders
---

`One.Calendar` reads and writes events in the user's calendars, and
reminders with due dates and completion state in their Reminders lists.

On iOS both go through `EKEventStore` from EventKit. On Android events go
through the Calendar Provider and land in the device's primary writable
calendar, which comes from an account such as Google; with none, `create`
rejects with `E_CALENDAR_UNAVAILABLE`. Android has no reminders store, so
reminder access reads `restricted`, reminder lists are empty and
`createReminder` rejects. On web
permissions read denied, lists are empty, `create`, `update` and
`createReminder` reject, and the other calls resolve without doing
anything.

## Usage

```tsx
import { One } from 'one'

const status = await One.Calendar.requestPermission()
if (status === 'fullAccess') {
  const startMs = Date.now() + 86_400_000
  const identifier = await One.Calendar.create({
    title: 'Team review',
    startMs,
    endMs: startMs + 3_600_000,
    allDay: false,
  })
  const events = await One.Calendar.list(startMs - 1, startMs + 3_600_001, 100)
  console.log(events.find((event) => event.identifier === identifier)?.title)
}
```

Events need full access; write-only access cannot read, not even events
the app created. Times are Unix milliseconds throughout.

## How it works

Set `native.app.calendar.usage` for events and
`native.app.calendar.remindersUsage` for reminders before prebuild; they
become `NSCalendarsFullAccessUsageDescription` and
`NSRemindersFullAccessUsageDescription`. Set only the ones your app uses.
Calendar calls run one at a time, in the order you make them.

`list` searches all visible calendars over an increasing range spanning
at most 366 days, with a whole-number limit from 1 to 500 (default 100),
returning events sorted by start time with identifier, title, times,
all-day flag, location, and each occurrence's recurrence rule. `create`
saves to the default writable calendar and returns the identifier.
`update` and `delete` address one occurrence by identifier plus the exact
start time from `list`, since a series shares one identifier across
occurrences; they change only that occurrence, never the series. Pass the
returned start time onward for later edits. Changes carry any combination
of title, times, all-day flag, and location; omitted fields keep their
values, and an empty location clears it.

Recurrence rules carry a daily, weekly, monthly, or yearly frequency, an
interval defaulting to 1, and at most one end: an occurrence count or an
end date. Leave both ends out for an ongoing series. The interval runs 1
to 1,000, the count 1 to 10,000. Reminders accept the same rule when a
due time is supplied. On iOS only the first incomplete reminder of a
repeating set is visible, so completing it reveals the next one; list
again after completion. Invalid input rejects with `E_CALENDAR_INPUT`.

## API reference

<PropsTable
  title="Methods: events"
  data={[
    {
      "name": "getPermissionStatus",
      "type": "() => CalendarPermissionStatus",
      "description": "The events status, without prompting."
    },
    {
      "name": "requestPermission",
      "type": "() => Promise<CalendarPermissionStatus>",
      "description": "Ask for full events access."
    },
    {
      "name": "list",
      "type": "(startMs: number, endMs: number, limit: number) => Promise<CalendarEvent[]>",
      "description": "Events in a range, by start time. Limit defaults to 100."
    },
    {
      "name": "create",
      "type": "(input: CalendarEventInput) => Promise<string>",
      "description": "Save an event. Resolves with its identifier."
    },
    {
      "name": "update",
      "type": "(identifier: string, originalStartMs: number, changes: CalendarEventChanges) => Promise<CalendarEvent>",
      "description": "Edit one occurrence. Resolves with its new fields."
    },
    {
      "name": "delete",
      "type": "(identifier: string, startMs: number) => Promise<void>",
      "description": "Remove the occurrence at that exact start time."
    }
  ]}
/>

<PropsTable
  title="Methods: reminders"
  data={[
    {
      "name": "getRemindersPermissionStatus",
      "type": "() => CalendarPermissionStatus",
      "description": "The reminders status, without prompting."
    },
    {
      "name": "requestRemindersPermission",
      "type": "() => Promise<CalendarPermissionStatus>",
      "description": "Ask for full reminders access."
    },
    {
      "name": "listReminders",
      "type": "(limit: number, includeCompleted: boolean) => Promise<ReminderInfo[]>",
      "description": "Reminders by due date, undated last. Defaults to 100, open only."
    },
    {
      "name": "createReminder",
      "type": "(input: ReminderInput) => Promise<string>",
      "description": "Save a reminder. Resolves with its identifier."
    },
    {
      "name": "setReminderCompleted",
      "type": "(identifier: string, completed: boolean) => Promise<void>",
      "description": "Complete or reopen a reminder."
    },
    {
      "name": "deleteReminder",
      "type": "(identifier: string) => Promise<void>",
      "description": "Remove a reminder."
    }
  ]}
/>

<PropsTable
  title="Event"
  source="calendar/contracts.ts#CalendarEvent"
  data={[
    {
      "name": "identifier",
      "type": "string",
      "description": "Shared across a series; pair with startMs."
    },
    {
      "name": "title",
      "type": "string",
      "description": "The event title."
    },
    {
      "name": "startMs",
      "type": "number",
      "description": "Start in Unix milliseconds."
    },
    {
      "name": "endMs",
      "type": "number",
      "description": "End in Unix milliseconds."
    },
    {
      "name": "allDay",
      "type": "boolean",
      "description": "Whether the event spans the day."
    },
    {
      "name": "location",
      "type": "string",
      "description": "The location, or empty."
    },
    {
      "name": "recurrence",
      "type": "CalendarRecurrence",
      "description": "The series rule, when repeating."
    }
  ]}
/>

<PropsTable
  title="New event"
  source="calendar/unavailable.ts#CalendarEventInput"
  data={[
    {
      "name": "title",
      "required": true,
      "type": "string",
      "description": "The event title."
    },
    {
      "name": "startMs",
      "required": true,
      "type": "number",
      "description": "Start in Unix milliseconds."
    },
    {
      "name": "endMs",
      "required": true,
      "type": "number",
      "description": "End in Unix milliseconds."
    },
    {
      "name": "allDay",
      "type": "boolean",
      "default": "false",
      "description": "Whether the event spans the day."
    },
    {
      "name": "recurrence",
      "type": "CalendarRecurrence",
      "description": "A repeat rule. Optional."
    }
  ]}
/>

<PropsTable
  title="Event changes"
  source="calendar/contracts.ts#CalendarEventChanges"
  data={[
    {
      "name": "title",
      "type": "string",
      "description": "A new title, or omit to keep it."
    },
    {
      "name": "startMs",
      "type": "number",
      "description": "A new start, or omit to keep it."
    },
    {
      "name": "endMs",
      "type": "number",
      "description": "A new end, or omit to keep it."
    },
    {
      "name": "allDay",
      "type": "boolean",
      "description": "A new all-day flag, or omit to keep it."
    },
    {
      "name": "location",
      "type": "string",
      "description": "A new location. Empty clears it."
    }
  ]}
/>

<PropsTable
  title="Recurrence"
  source="calendar/contracts.ts#CalendarRecurrence"
  data={[
    {
      "name": "frequency",
      "type": "CalendarRecurrenceFrequency",
      "description": "Daily, weekly, monthly, or yearly."
    },
    {
      "name": "interval",
      "type": "number",
      "description": "Every nth period. Default 1."
    },
    {
      "name": "endDateMs",
      "type": "number",
      "description": "Stop after this time. At most one end."
    },
    {
      "name": "occurrenceCount",
      "type": "number",
      "description": "Stop after this many. At most one end."
    }
  ]}
/>

<PropsTable
  title="New reminder"
  source="calendar/contracts.ts#ReminderInput"
  data={[
    {
      "name": "title",
      "required": true,
      "type": "string",
      "description": "The reminder title."
    },
    {
      "name": "dueMs",
      "type": "number",
      "description": "Due in Unix milliseconds. Optional."
    },
    {
      "name": "recurrence",
      "type": "CalendarRecurrence",
      "description": "A repeat rule. Needs a due time."
    }
  ]}
/>

<PropsTable
  title="Reminder"
  source="calendar/contracts.ts#ReminderInfo"
  data={[
    {
      "name": "identifier",
      "type": "string",
      "description": "The stable id for completion and delete."
    },
    {
      "name": "title",
      "type": "string",
      "description": "The reminder title."
    },
    {
      "name": "completed",
      "type": "boolean",
      "description": "Whether it is done."
    },
    {
      "name": "dueMs",
      "type": "number",
      "description": "Due in Unix milliseconds, when dated."
    },
    {
      "name": "recurrence",
      "type": "CalendarRecurrence",
      "description": "The repeat rule, when repeating."
    }
  ]}
/>

## Platform differences

| | iOS | Android | Web |
| --- | --- | --- | --- |
| Events | System calendars | Calendar Provider | Empty lists |
| Reminders | System Reminders | Restricted, empty lists | Empty lists |
| Access | Full or write-only | Full or write-only | Denied |
| Setup | A usage string each | `calendar.usage` adds the permissions | None |

## Limits and gotchas

- **Occurrences share one identifier.** Pass the occurrence's own `startMs`
  from `list` to `update` and `delete`, and use the returned start time
  for the next edit.
- **Edits touch one occurrence.** There is no edit-the-series call;
  changing every occurrence means changing each one.
- **Write-only cannot read.** Even events the app created stay unreadable
  without full access.
- **Android edits occurrences as exceptions.** In a calendar that has not
  synced yet, such as a device-only calendar, Android's calendar provider
  leaves a series' other occurrences out of `list` after one occurrence is
  edited or deleted, until it next rebuilds its instances. Synced account
  calendars are not affected.
- **A repeat rule takes at most one end.** Count and end date together
  reject with `E_CALENDAR_INPUT`.
- **Ask before changing calendars.** Creating, editing, and deleting change
  the user's real schedule; confirm in your UI first.

## Examples

### List this week's events

```tsx
import { useEffect, useState } from 'react'
import { One } from 'one'

type WeekEvent = Awaited<ReturnType<typeof One.Calendar.list>>[number]

function ThisWeek() {
  const [events, setEvents] = useState<WeekEvent[]>([])

  useEffect(() => {
    async function load() {
      const status = await One.Calendar.requestPermission()
      if (status !== 'fullAccess') return
      const now = Date.now()
      setEvents(await One.Calendar.list(now, now + 7 * 86_400_000, 100))
    }
    load()
  }, [])

  return (
    <>
      {events.map((event) => (
        <span key={`${event.identifier}${event.startMs}`}>
          {event.title} at {new Date(event.startMs).toLocaleString()}
        </span>
      ))}
    </>
  )
}
```

The key pairs identifier with start time because a series reuses one
identifier across occurrences.

### Move an event to a room

```tsx
import { One } from 'one'

async function moveToRoom(identifier: string, startMs: number, room: string) {
  const updated = await One.Calendar.update(identifier, startMs, {
    location: room,
  })
  console.log('Moved', updated.title, 'to', updated.location)
  return updated
}
```

Only the location changes; omitted fields keep their values. The returned
event carries what a follow-up edit or delete needs.

### Remind and complete

```tsx
import { One } from 'one'

async function reportReminder() {
  if ((await One.Calendar.requestRemindersPermission()) !== 'fullAccess') return
  const identifier = await One.Calendar.createReminder({
    title: 'Send the report',
    dueMs: Date.now() + 86_400_000,
  })
  const open = await One.Calendar.listReminders(100, false)
  console.log('Open reminders:', open.length)
  await One.Calendar.setReminderCompleted(identifier, true)
}
```

`listReminders` returns open reminders unless you pass `true` for
completed ones. A repeating reminder shows its next occurrence on the
following list after you complete it.
