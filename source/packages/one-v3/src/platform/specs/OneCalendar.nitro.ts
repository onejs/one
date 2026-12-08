import type {
  CalendarPermissionStatus,
  CalendarEventInput,
  CalendarRecurrenceFrequency,
  CalendarRecurrence,
  CalendarEvent,
  CalendarEventChanges,
  ReminderInput,
  ReminderInfo,
} from '../calendar/contracts'
import type { HybridObject } from 'react-native-nitro-modules'

export interface OneCalendar extends HybridObject<{ android: 'kotlin' }> {
  getPermissionStatus(): CalendarPermissionStatus
  requestPermission(): Promise<CalendarPermissionStatus>
  list(startMs: number, endMs: number, limit: number): Promise<CalendarEvent[]>
  create(input: CalendarEventInput): Promise<string>
  update(
    identifier: string,
    originalStartMs: number,
    changes: CalendarEventChanges,
  ): Promise<CalendarEvent>
  remove(identifier: string, startMs: number): Promise<void>
  getRemindersPermissionStatus(): CalendarPermissionStatus
  requestRemindersPermission(): Promise<CalendarPermissionStatus>
  listReminders(limit: number, includeCompleted: boolean): Promise<ReminderInfo[]>
  createReminder(input: ReminderInput): Promise<string>
  setReminderCompleted(identifier: string, completed: boolean): Promise<void>
  removeReminder(identifier: string): Promise<void>
}
