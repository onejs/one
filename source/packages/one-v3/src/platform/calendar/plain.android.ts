import { callAndroidService, callAndroidServiceSync } from '../androidService'
import { Calendar as unavailable, type CalendarEventInput } from './unavailable'
import type {
  CalendarEvent,
  CalendarEventChanges,
  CalendarPermissionStatus,
  ReminderInput,
} from './contracts'

export type * from './unavailable'

const call = <Result>(method: string, options?: object) =>
  callAndroidService<Result>('Calendar', method, options)

// events run on CalendarContract; Android has no reminders store, so reminders
// read restricted and keep the unavailable contract
export const Calendar = Object.freeze({
  getPermissionStatus: (): CalendarPermissionStatus =>
    callAndroidServiceSync('Calendar', 'getPermissionStatus'),
  requestPermission: () => call<CalendarPermissionStatus>('requestPermission'),
  list: (startMs: number, endMs: number, limit = 100) =>
    call<CalendarEvent[]>('list', { startMs, endMs, limit }),
  create: (input: CalendarEventInput) =>
    call<string>('create', { input: { ...input, allDay: input.allDay ?? false } }),
  update: (identifier: string, originalStartMs: number, changes: CalendarEventChanges) =>
    call<CalendarEvent>('update', { identifier, originalStartMs, changes }),
  delete: (identifier: string, startMs: number) =>
    call<void>('remove', { identifier, startMs }),
  getRemindersPermissionStatus: (): CalendarPermissionStatus => 'restricted',
  requestRemindersPermission: (): Promise<CalendarPermissionStatus> =>
    Promise.resolve('restricted'),
  listReminders: unavailable.listReminders,
  createReminder: (_input: ReminderInput): Promise<string> =>
    Promise.reject(
      Object.assign(
        new Error('Calendar.createReminder: Android has no reminders store'),
        {
          code: 'E_REMINDERS_UNAVAILABLE',
        },
      ),
    ),
  setReminderCompleted: unavailable.setReminderCompleted,
  deleteReminder: unavailable.deleteReminder,
})
