import { oneError, type OneError } from '../errors'
import { callSDKMethodAsync } from '../sdk/wire'
import {
  Bundle,
  CharacterSet,
  EKEvent,
  EKEventStore,
  EKRecurrenceEnd,
  EKRecurrenceRule,
  EKReminder,
  NativeCalendar,
  NSString,
  type EKCalendarItem,
} from './sdk'
import type { OneErrorCode } from '../errorCodes'
import type {
  CalendarEvent,
  CalendarEventChanges,
  CalendarEventInput,
  CalendarPermissionStatus,
  CalendarRecurrence,
  ReminderInfo,
  ReminderInput,
} from './contracts'

let eventStore: EKEventStore | undefined
const store = () => (eventStore ??= EKEventStore.init())

// one serial chain replaces the old native serial queue. awaits yield the js
// thread, so every blocking store section holds this chain to keep two
// mutations from interleaving. the chain always resolves so one failure never
// poisons later operations.
let chain: Promise<void> = Promise.resolve()
function exclusive<T>(work: () => Promise<T>): Promise<T> {
  const result = chain.then(work, work)
  chain = result.then(
    () => undefined,
    () => undefined,
  )
  return result
}
const trim = (value: string) =>
  NSString.initString(value).trimmingCharacters(CharacterSet.whitespacesAndNewlines)
const finiteTime = (value: number) =>
  Number.isFinite(value) && Math.abs(value) <= 8_640_000_000_000_000
const whole = (value: number, maximum: number) =>
  Number.isInteger(value) && value >= 1 && value <= maximum

function failure(code: OneErrorCode, operation: string, detail: string): OneError {
  return oneError(code, `Calendar.${operation}: ${detail}`)
}

function detail(error: unknown): string {
  return error instanceof Error ? error.message : String(error)
}

function getPermissionStatus(): CalendarPermissionStatus {
  return EKEventStore.authorizationStatus('event')
}

function getRemindersPermissionStatus(): CalendarPermissionStatus {
  return EKEventStore.authorizationStatus('reminder')
}

function access(operation: string, reminders = false, needsAccess = true): void {
  const key = reminders
    ? 'NSRemindersFullAccessUsageDescription'
    : 'NSCalendarsFullAccessUsageDescription'
  const usage = Bundle.main.object(key)
  const prefix = reminders ? 'E_REMINDERS' : 'E_CALENDAR'
  if (typeof usage !== 'string' || !trim(usage)) {
    throw failure(
      `${prefix}_MANIFEST`,
      operation,
      `set native.app.calendar.${reminders ? 'remindersUsage' : 'usage'}`,
    )
  }
  if (
    needsAccess &&
    (reminders ? getRemindersPermissionStatus() : getPermissionStatus()) !== 'fullAccess'
  ) {
    throw failure(
      `${prefix}_PERMISSION`,
      operation,
      `full ${reminders ? 'reminders' : 'calendar'} access is required`,
    )
  }
}

function request(reminders: boolean): Promise<CalendarPermissionStatus> {
  const operation = reminders ? 'requestRemindersPermission' : 'requestPermission'
  // release the queue while the system permission dialog is open.
  let dialog!: Promise<CalendarPermissionStatus>
  return exclusive(async () => {
    access(operation, reminders, false)
    const status = reminders ? getRemindersPermissionStatus : getPermissionStatus
    const pending = reminders
      ? store().requestFullAccessToReminders()
      : store().requestFullAccessToEvents()
    dialog = pending.then(status, (error: unknown) => {
      const current = status()
      if (current !== 'notDetermined') return current
      throw failure(
        `E_${reminders ? 'REMINDERS' : 'CALENDAR'}_PERMISSION`,
        operation,
        detail(error),
      )
    })
  }).then(() => dialog)
}

function recurrenceInfo(item: EKCalendarItem): CalendarRecurrence | undefined {
  const rule = item.recurrenceRules?.[0]
  if (!rule || !['daily', 'weekly', 'monthly', 'yearly'].includes(rule.frequency)) return
  const end = rule.recurrenceEnd
  return {
    frequency: rule.frequency,
    interval: rule.interval,
    endDateMs: end?.endDate?.getTime(),
    occurrenceCount: end && end.occurrenceCount > 0 ? end.occurrenceCount : undefined,
  }
}

function recurrenceRule(
  value: CalendarRecurrence,
  startMs: number,
): EKRecurrenceRule | null {
  const interval = value.interval ?? 1
  if (
    !whole(interval, 1_000) ||
    (value.endDateMs !== undefined && value.occurrenceCount !== undefined) ||
    (value.endDateMs !== undefined &&
      (!Number.isFinite(value.endDateMs) ||
        value.endDateMs < startMs ||
        value.endDateMs > 8_640_000_000_000_000)) ||
    (value.occurrenceCount !== undefined && !whole(value.occurrenceCount, 10_000))
  )
    return null
  const end =
    value.occurrenceCount !== undefined
      ? EKRecurrenceEnd.initOccurrenceCount(value.occurrenceCount)
      : value.endDateMs !== undefined
        ? EKRecurrenceEnd.initEnd(new Date(value.endDateMs))
        : undefined
  return EKRecurrenceRule.initRecurrenceWithIntervalEnd(value.frequency, interval, end)
}

function info(event: EKEvent): CalendarEvent | undefined {
  const identifier = event.eventIdentifier
  if (identifier === null) return
  return {
    identifier,
    title: event.title ?? '',
    startMs: event.startDate!.getTime(),
    endMs: event.endDate!.getTime(),
    allDay: event.isAllDay,
    location: event.location ?? '',
    recurrence: recurrenceInfo(event),
  }
}

async function occurrence(
  identifier: string,
  startMs: number,
): Promise<EKEvent | undefined> {
  const predicate = store().predicateForEvents(
    new Date(startMs - 1_000),
    new Date(startMs + 1_000),
  )
  const events = await callSDKMethodAsync(store(), 'events', predicate)
  return events.find(
    (event) =>
      event.eventIdentifier === identifier &&
      Math.abs(event.startDate!.getTime() - startMs) < 1_000,
  )
}

async function list(
  startMs: number,
  endMs: number,
  limit: number,
): Promise<CalendarEvent[]> {
  return exclusive(async () => {
    access('list')
    if (
      !Number.isFinite(startMs) ||
      !Number.isFinite(endMs) ||
      endMs <= startMs ||
      endMs - startMs > 366 * 86_400_000 ||
      !whole(limit, 500)
    ) {
      throw failure(
        'E_CALENDAR_INPUT',
        'list',
        'use a range up to 366 days and a limit from 1 to 500',
      )
    }
    const events = await callSDKMethodAsync(
      store(),
      'events',
      store().predicateForEvents(new Date(startMs), new Date(endMs)),
    )
    return events
      .sort((a, b) => a.startDate!.getTime() - b.startDate!.getTime())
      .slice(0, limit)
      .flatMap((event) => {
        const result = info(event)
        return result ? [result] : []
      })
  })
}

async function create(input: CalendarEventInput): Promise<string> {
  return exclusive(async () => {
    access('create')
    const title = trim(input.title)
    if (
      !title ||
      !Number.isFinite(input.startMs) ||
      !Number.isFinite(input.endMs) ||
      input.endMs <= input.startMs
    ) {
      throw failure(
        'E_CALENDAR_INPUT',
        'create',
        'title and increasing finite times are required',
      )
    }
    const rule = input.recurrence
      ? recurrenceRule(input.recurrence, input.startMs)
      : undefined
    if (rule === null)
      throw failure(
        'E_CALENDAR_INPUT',
        'create',
        'recurrence needs a whole-number interval and one valid end',
      )
    const calendar = store().defaultCalendarForNewEvents
    if (!calendar)
      throw failure(
        'E_CALENDAR_UNAVAILABLE',
        'create',
        'no writable calendar is available',
      )
    const event = EKEvent.init(store())
    event.calendar = calendar
    event.title = title
    event.startDate = new Date(input.startMs)
    event.endDate = new Date(input.endMs)
    event.isAllDay = input.allDay
    if (rule) event.addRecurrenceRule(rule)
    try {
      await callSDKMethodAsync(store(), 'saveSpanCommit', event, 'thisEvent', true)
    } catch (error) {
      throw failure('E_CALENDAR_SAVE', 'create', detail(error))
    }
    const identifier = event.eventIdentifier
    if (identifier === null)
      throw failure('E_CALENDAR_SAVE', 'create', 'saved event has no identifier')
    return identifier
  })
}

async function update(
  identifier: string,
  originalStartMs: number,
  changes: CalendarEventChanges,
): Promise<CalendarEvent> {
  return exclusive(async () => {
    access('update')
    if (
      !trim(identifier) ||
      !finiteTime(originalStartMs) ||
      [
        changes.title,
        changes.startMs,
        changes.endMs,
        changes.allDay,
        changes.location,
      ].every((value) => value === undefined)
    ) {
      throw failure(
        'E_CALENDAR_INPUT',
        'update',
        'an event and at least one change are required',
      )
    }
    const event = await occurrence(identifier, originalStartMs)
    if (!event)
      throw failure('E_CALENDAR_NOT_FOUND', 'update', 'event occurrence was not found')
    const startMs = changes.startMs ?? event.startDate!.getTime()
    const endMs = changes.endMs ?? event.endDate!.getTime()
    if (!finiteTime(startMs) || !finiteTime(endMs) || endMs <= startMs) {
      throw failure('E_CALENDAR_INPUT', 'update', 'increasing finite times are required')
    }
    if (changes.title !== undefined) {
      const title = trim(changes.title)
      if (!title) throw failure('E_CALENDAR_INPUT', 'update', 'title cannot be empty')
      event.title = title
    }
    event.startDate = new Date(startMs)
    event.endDate = new Date(endMs)
    event.isAllDay = changes.allDay ?? event.isAllDay
    if (changes.location !== undefined) event.location = changes.location
    try {
      await callSDKMethodAsync(store(), 'saveSpanCommit', event, 'thisEvent', true)
    } catch (error) {
      throw failure('E_CALENDAR_SAVE', 'update', detail(error))
    }
    const result = info(event)
    if (!result)
      throw failure('E_CALENDAR_SAVE', 'update', 'saved event has no identifier')
    return result
  })
}

async function remove(identifier: string, startMs: number): Promise<void> {
  return exclusive(async () => {
    access('delete')
    if (!trim(identifier) || !finiteTime(startMs))
      throw failure(
        'E_CALENDAR_INPUT',
        'delete',
        'identifier and finite start time are required',
      )
    const event = await occurrence(identifier, startMs)
    if (!event)
      throw failure('E_CALENDAR_NOT_FOUND', 'delete', 'event occurrence was not found')
    try {
      await callSDKMethodAsync(store(), 'removeSpanCommit', event, 'thisEvent', true)
    } catch (error) {
      throw failure('E_CALENDAR_DELETE', 'delete', detail(error))
    }
  })
}

function dueDate(reminder: EKReminder): Date | null {
  const components = reminder.dueDateComponents
  return components ? NativeCalendar.current.dateFrom(components) : null
}

function reminderInfo(reminder: EKReminder, date = dueDate(reminder)): ReminderInfo {
  return {
    identifier: reminder.calendarItemIdentifier,
    title: reminder.title ?? '',
    completed: reminder.isCompleted,
    dueMs: date?.getTime(),
    recurrence: recurrenceInfo(reminder),
  }
}

async function listReminders(
  limit: number,
  includeCompleted: boolean,
): Promise<ReminderInfo[]> {
  // the old queue started the fetch, released during the callback, then
  // re-entered for sorting. mirror that: initiate under the chain, wait
  // outside, then sort under the chain so property reads stay serialized.
  let fetched!: Promise<Array<EKReminder> | null>
  await exclusive(async () => {
    access('listReminders', true)
    if (!whole(limit, 500))
      throw failure(
        'E_REMINDERS_INPUT',
        'listReminders',
        'use a whole-number limit from 1 to 500',
      )
    const predicate = includeCompleted
      ? store().predicateForReminders()
      : store().predicateForIncompleteReminders()
    fetched = new Promise<Array<EKReminder> | null>((resolve) => {
      store().fetchReminders(predicate, (reminders) => resolve(reminders))
    })
  })
  const reminders = await fetched
  return exclusive(async () => {
    const dated = (reminders ?? []).map((reminder) => ({
      reminder,
      date: dueDate(reminder),
    }))
    dated.sort((a, b) => {
      const left = a.date?.getTime(),
        right = b.date?.getTime()
      if (left !== right) return (left ?? Infinity) - (right ?? Infinity)
      return NSString.initString(a.reminder.title ?? '').compare(
        b.reminder.title ?? '',
      ) === 'orderedAscending'
        ? -1
        : (a.reminder.title ?? '') === (b.reminder.title ?? '')
          ? 0
          : 1
    })
    return dated.slice(0, limit).map(({ reminder, date }) => reminderInfo(reminder, date))
  })
}

async function createReminder(input: ReminderInput): Promise<string> {
  return exclusive(async () => {
    access('createReminder', true)
    const title = trim(input.title)
    if (!title || (input.dueMs !== undefined && !finiteTime(input.dueMs))) {
      throw failure(
        'E_REMINDERS_INPUT',
        'createReminder',
        'use a non-empty title and finite due time when supplied',
      )
    }
    const rule =
      input.recurrence && input.dueMs !== undefined
        ? recurrenceRule(input.recurrence, input.dueMs)
        : undefined
    if (input.recurrence && !rule)
      throw failure(
        'E_REMINDERS_INPUT',
        'createReminder',
        'recurrence needs a due time and a valid rule',
      )
    const calendar = store().defaultCalendarForNewReminders()
    if (!calendar)
      throw failure(
        'E_REMINDERS_UNAVAILABLE',
        'createReminder',
        'no writable reminders list is available',
      )
    const reminder = EKReminder.init(store())
    reminder.calendar = calendar
    reminder.title = title
    if (input.dueMs !== undefined)
      reminder.dueDateComponents = NativeCalendar.current.dateComponentsFrom(
        ['year', 'month', 'day', 'hour', 'minute', 'second', 'timeZone'],
        new Date(input.dueMs),
      )
    if (rule) reminder.addRecurrenceRule(rule)
    try {
      await callSDKMethodAsync(store(), 'saveCommit', reminder, true)
    } catch (error) {
      throw failure('E_REMINDERS_SAVE', 'createReminder', detail(error))
    }
    return reminder.calendarItemIdentifier
  })
}

async function findReminder(identifier: string, operation: string): Promise<EKReminder> {
  access(operation, true)
  if (!trim(identifier))
    throw failure('E_REMINDERS_INPUT', operation, 'identifier is required')
  const item = await callSDKMethodAsync(store(), 'calendarItem', identifier)
  if (!(item instanceof EKReminder))
    throw failure('E_REMINDERS_NOT_FOUND', operation, 'reminder was not found')
  return item
}

async function setReminderCompleted(
  identifier: string,
  completed: boolean,
): Promise<void> {
  return exclusive(async () => {
    const reminder = await findReminder(identifier, 'setReminderCompleted')
    reminder.isCompleted = completed
    try {
      await callSDKMethodAsync(store(), 'saveCommit', reminder, true)
    } catch (error) {
      throw failure('E_REMINDERS_SAVE', 'setReminderCompleted', detail(error))
    }
  })
}

async function removeReminder(identifier: string): Promise<void> {
  return exclusive(async () => {
    const reminder = await findReminder(identifier, 'deleteReminder')
    try {
      await callSDKMethodAsync(store(), 'removeCommit', reminder, true)
    } catch (error) {
      throw failure('E_REMINDERS_DELETE', 'deleteReminder', detail(error))
    }
  })
}

export function calendarNative() {
  return {
    getPermissionStatus,
    requestPermission: () => request(false),
    list,
    create,
    update,
    remove,
    getRemindersPermissionStatus,
    requestRemindersPermission: () => request(true),
    listReminders,
    createReminder,
    setReminderCompleted,
    removeReminder,
  }
}
