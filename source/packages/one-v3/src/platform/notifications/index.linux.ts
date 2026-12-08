import { Notifications as shared } from './shared'
import type { NotificationPermissionResponse, NotificationScheduleInput } from './types'

export type * from './types'

declare global {
  function __peachCall(
    op: 'sendLinuxNotification',
    id: string,
    title: string,
    body: string,
  ): Promise<void>
  function __peachCall(op: 'withdrawLinuxNotification', id: string): Promise<void>
}

const sent = new Set<string>()

async function getPermissions(): Promise<NotificationPermissionResponse> {
  return { status: 'granted', granted: true, canAskAgain: false }
}

async function schedule({
  identifier,
  content,
  trigger,
}: NotificationScheduleInput): Promise<string> {
  if (trigger !== null)
    throw new Error('Notifications.schedule on Linux requires an immediate trigger')
  const id = identifier ?? crypto.randomUUID()
  const body = [content.subtitle, content.body].filter(Boolean).join('\n')
  await __peachCall('sendLinuxNotification', id, content.title ?? '', body)
  sent.add(id)
  return id
}

async function dismiss(id: string) {
  await __peachCall('withdrawLinuxNotification', id)
  sent.delete(id)
}

async function dismissAll() {
  for (const id of sent) await dismiss(id)
}

export const Notifications = Object.freeze({
  ...shared,
  getPermissions,
  requestPermissions: getPermissions,
  schedule,
  dismiss,
  dismissAll,
})
