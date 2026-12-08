export const dateComponents = {
  date: 'date',
  time: 'hourAndMinute',
  'datetime-local': 'dateAndTime',
} as const

export type DateInputType = keyof typeof dateComponents

function twoDigits(value: number) {
  return String(value).padStart(2, '0')
}

export function formatDateInput(type: DateInputType, timestamp: number): string {
  const date = new Date(timestamp)
  const year = String(date.getFullYear()).padStart(4, '0')
  const day =
    year + '-' + twoDigits(date.getMonth() + 1) + '-' + twoDigits(date.getDate())
  const time = twoDigits(date.getHours()) + ':' + twoDigits(date.getMinutes())
  return type === 'date' ? day : type === 'time' ? time : day + 'T' + time
}

export function parseDateInput(type: DateInputType, value: unknown): number | undefined {
  if (typeof value !== 'string') return
  const local =
    type === 'date' ? value + 'T00:00' : type === 'time' ? '1970-01-01T' + value : value
  if (!/^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}$/.test(local)) return
  const stamp = new Date(local).getTime()
  if (Number.isFinite(stamp) && formatDateInput(type, stamp) === value) return stamp
}
