import type { WidgetActionEvent } from './types'

export function readAction(value: unknown): WidgetActionEvent {
  if (
    value &&
    typeof value === 'object' &&
    'id' in value &&
    typeof value.id === 'string' &&
    'action' in value &&
    typeof value.action === 'string' &&
    'timestampMs' in value &&
    typeof value.timestampMs === 'number'
  ) {
    const actionValue = 'value' in value ? value.value : null
    if (actionValue === null || typeof actionValue === 'string')
      return {
        id: value.id,
        action: value.action,
        value: actionValue,
        timestampMs: value.timestampMs,
      }
  }
  throw new Error('Invalid widget action')
}
