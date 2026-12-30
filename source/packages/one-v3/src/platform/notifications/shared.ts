import { NotificationsPermissionError, oneError } from '../errors'
import {
  DEFAULT_ACTION_IDENTIFIER,
  assertCategoryActions,
  assertCategoryIdentifier,
  assertCategoryOptions,
  toNativeImportance,
} from './types'
import type {
  DevicePushToken,
  Notification,
  NotificationAction,
  NotificationCategory,
  NotificationCategoryOptions,
  NotificationChannel,
  NotificationChannelInput,
  NotificationHandlerInput,
  NotificationPermissionRequest,
  NotificationPermissionResponse,
  NotificationResponse,
  NotificationScheduleInput,
  NotificationSubscription,
  ScheduledNotification,
} from './types'

export type * from './types'

async function getPermissions(): Promise<NotificationPermissionResponse> {
  const permission = globalThis.Notification?.permission
  return {
    status:
      permission === 'granted'
        ? 'granted'
        : permission === 'default'
          ? 'undetermined'
          : 'denied',
    granted: permission === 'granted',
    canAskAgain: permission === 'default',
  }
}

async function requestPermissions(
  _options: NotificationPermissionRequest = {},
): Promise<NotificationPermissionResponse> {
  if (globalThis.Notification?.permission === 'default')
    await globalThis.Notification.requestPermission()
  return getPermissions()
}

// interactive categories: validated like native, then resolved without a
// native runtime. set echoes the registered category, the list stays
// empty, and deletes resolve false.
function setCategory(
  identifier: string,
  actions: NotificationAction[],
  options?: NotificationCategoryOptions,
): Promise<NotificationCategory> {
  assertCategoryIdentifier(identifier, 'setCategory')
  assertCategoryActions(actions, 'setCategory')
  assertCategoryOptions(options, 'setCategory')
  const category: NotificationCategory = {
    identifier,
    actions: actions.map((action) => ({ ...action })),
  }
  if (options !== undefined) {
    category.options = { ...options }
  }
  return Promise.resolve(category)
}

async function getCategories(): Promise<NotificationCategory[]> {
  return []
}

async function deleteCategory(identifier: string): Promise<boolean> {
  assertCategoryIdentifier(identifier, 'deleteCategory')
  return false
}

async function getBadgeCount(): Promise<number> {
  return 0
}

async function setBadgeCount(_count: number): Promise<boolean> {
  return false
}

async function setChannel(
  _channelId: string,
  channel: NotificationChannelInput,
): Promise<NotificationChannel | null> {
  toNativeImportance(channel.importance)
  return null
}

async function getChannel(_channelId: string): Promise<NotificationChannel | null> {
  return null
}

async function getChannels(): Promise<NotificationChannel[]> {
  return []
}

async function deleteChannel(_channelId: string): Promise<void> {}

const inert: NotificationSubscription = { remove: () => {} }

function addReceivedListener(
  _listener: (notification: Notification) => void,
): NotificationSubscription {
  return inert
}

function addResponseReceivedListener(
  _listener: (response: NotificationResponse) => void,
): NotificationSubscription {
  return inert
}

async function getDevicePushToken(): Promise<DevicePushToken> {
  throw new Error('Notifications.getDevicePushToken needs an iOS or Android build')
}

function isPushAvailable() {
  return false
}

function addPushTokenListener(
  _listener: (token: DevicePushToken) => void,
): NotificationSubscription {
  return inert
}

function setHandler(_handler: NotificationHandlerInput | null): void {}

function getLastResponse(): NotificationResponse | null {
  return null
}

function clearLastResponse(): void {}

function getPendingResponses(): NotificationResponse[] {
  return []
}

function acknowledgeResponse(_identifier: string): void {}

const presented = new Map<
  string,
  {
    handle: InstanceType<typeof globalThis.Notification>
    value: Notification
  }
>()

async function schedule(request: NotificationScheduleInput): Promise<string> {
  if (globalThis.Notification?.permission !== 'granted')
    throw oneError(
      'E_NOTIFICATIONS_PERMISSION',
      'Notifications.schedule needs browser notification permission',
    )
  if (request.trigger !== null)
    throw new Error('Notifications.schedule on web requires an immediate trigger')
  const identifier = request.identifier ?? crypto.randomUUID()
  const {
    title = '',
    body = '',
    subtitle = '',
    data = {},
    sound,
    badge,
    categoryIdentifier,
  } = request.content
  const handle = new globalThis.Notification(title, {
    body,
    tag: identifier,
    data,
    silent: sound === false,
  })
  const value: Notification = {
    date: Date.now(),
    request: {
      identifier,
      content: {
        title,
        body,
        subtitle,
        data,
        sound: sound !== false,
        badge: badge ?? null,
        categoryIdentifier: categoryIdentifier ?? null,
      },
      trigger: { type: 'timeInterval', seconds: 0, repeats: false },
    },
  }
  presented.get(identifier)?.handle.close()
  presented.set(identifier, { handle, value })
  handle.addEventListener('close', () => {
    if (presented.get(identifier)?.handle === handle) presented.delete(identifier)
  })
  return identifier
}

async function cancelScheduled(_identifier: string): Promise<void> {}

async function cancelAllScheduled(): Promise<void> {}

async function getAllScheduled(): Promise<ScheduledNotification[]> {
  return []
}

async function getPresented(): Promise<Notification[]> {
  return [...presented.values()].map(({ value }) => value)
}

async function dismiss(identifier: string): Promise<void> {
  presented.get(identifier)?.handle.close()
  presented.delete(identifier)
}

async function dismissAll(): Promise<void> {
  for (const { handle } of presented.values()) handle.close()
  presented.clear()
}

export const Notifications = Object.freeze({
  PermissionError: NotificationsPermissionError,
  getPermissions,
  requestPermissions,
  getBadgeCount,
  setBadgeCount,
  setCategory,
  getCategories,
  deleteCategory,
  setChannel,
  getChannel,
  getChannels,
  deleteChannel,
  addReceivedListener,
  addResponseReceivedListener,
  getDevicePushToken,
  isPushAvailable,
  addPushTokenListener,
  setHandler,
  getLastResponse,
  clearLastResponse,
  getPendingResponses,
  acknowledgeResponse,
  schedule,
  cancelScheduled,
  cancelAllScheduled,
  getAllScheduled,
  getPresented,
  dismiss,
  dismissAll,
  DEFAULT_ACTION_IDENTIFIER,
})
