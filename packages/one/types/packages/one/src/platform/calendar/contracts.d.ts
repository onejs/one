export type CalendarPermissionStatus = 'notDetermined' | 'restricted' | 'denied' | 'writeOnly' | 'fullAccess';
export interface CalendarEventInput {
    title: string;
    startMs: number;
    endMs: number;
    allDay: boolean;
    recurrence?: CalendarRecurrence;
}
export type CalendarRecurrenceFrequency = 'daily' | 'weekly' | 'monthly' | 'yearly';
export interface CalendarRecurrence {
    frequency: CalendarRecurrenceFrequency;
    interval?: number;
    endDateMs?: number;
    occurrenceCount?: number;
}
export interface CalendarEvent {
    identifier: string;
    title: string;
    startMs: number;
    endMs: number;
    allDay: boolean;
    location: string;
    recurrence?: CalendarRecurrence;
}
export interface CalendarEventChanges {
    title?: string;
    startMs?: number;
    endMs?: number;
    allDay?: boolean;
    location?: string;
}
export interface ReminderInput {
    title: string;
    dueMs?: number;
    recurrence?: CalendarRecurrence;
}
export interface ReminderInfo {
    identifier: string;
    title: string;
    completed: boolean;
    dueMs?: number;
    recurrence?: CalendarRecurrence;
}
