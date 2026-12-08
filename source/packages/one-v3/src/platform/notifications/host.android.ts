import { rethrowNativeError } from '../nativeError'
import { ForegroundHandler } from './handlerState'
import { Notifications as unsupported } from './index.ts'
import { fromNativeImportance, toNativeImportance } from './types'
import type {
  DevicePushToken,
  Notification,
  NotificationBehavior,
  NotificationChannel,
  NotificationChannelInput,
  NotificationHandlerInput,
  NotificationPermissionResponse,
  NotificationResponse,
  NotificationScheduleInput,
  ScheduledNotification,
} from './types'

interface AndroidChannel extends Omit<NotificationChannel, 'importance'> {
  importance: number
}

interface NotificationsCommands {
  getPermissions: { input: null; output: NotificationPermissionResponse }
  schedule: { input: ScheduledNotification; output: string }
  getAllScheduled: { input: null; output: ScheduledNotification[] }
  cancelScheduled: { input: string; output: null }
  cancelAllScheduled: { input: null; output: null }
  getPresented: { input: null; output: Notification[] }
  dismiss: { input: string; output: null }
  dismissAll: { input: null; output: null }
  getLastResponse: { input: null; output: NotificationResponse | null }
  clearLastResponse: { input: null; output: null }
  getPendingResponses: { input: null; output: NotificationResponse[] }
  acknowledgeResponse: { input: string; output: null }
  setChannel: {
    input: {
      channelId: string
      channel: Omit<NotificationChannelInput, 'importance'> & { importance: number }
    }
    output: AndroidChannel | null
  }
  getChannel: { input: string; output: AndroidChannel | null }
  getChannels: { input: null; output: AndroidChannel[] }
  deleteChannel: { input: string; output: null }
  registerPush: { input: null; output: boolean }
  present: {
    input: { requestId: string; behavior: NotificationBehavior }
    output: null
  }
}

type NativeEvent =
  | { type: 'permission'; value: NotificationPermissionResponse }
  | { type: 'received'; value: { requestId: string; notification: Notification } }
  | { type: 'response'; value: NotificationResponse }
  | { type: 'pushRegistration'; value: DevicePushToken | { error: string } }
  | { type: 'pushToken'; value: DevicePushToken }

declare global {
  function __peachCall<Key extends keyof NotificationsCommands>(
    operation: 'notificationsCommand',
    command: Key,
    input: string,
  ): NotificationsCommands[Key]['output']
  function __peachCall(
    operation: 'notificationsEvents',
    listener: (event: NativeEvent) => void,
  ): void
  function __peachCall(operation: 'notificationsRequestPermission'): boolean
}

function command<Key extends keyof NotificationsCommands>(
  method: Key,
  input: NotificationsCommands[Key]['input'],
) {
  try {
    return __peachCall('notificationsCommand', method, JSON.stringify(input))
  } catch (error) {
    return rethrowNativeError(error)
  }
}

const received = new Set<(notification: Notification) => void>()
const responses = new Set<(response: NotificationResponse) => void>()
const tokens = new Set<(token: DevicePushToken) => void>()
const foreground = new ForegroundHandler((requestId, behavior) => {
  command('present', { requestId, behavior })
})
let listening = false
let permission: Promise<NotificationPermissionResponse> | undefined
let resolvePermission: ((value: NotificationPermissionResponse) => void) | undefined
let registration: Promise<DevicePushToken> | undefined
let completeRegistration:
  | ((value: DevicePushToken | { error: string }) => void)
  | undefined

function listen() {
  if (listening) return
  __peachCall('notificationsEvents', (event) => {
    if (event.type === 'permission') {
      resolvePermission?.(event.value)
      resolvePermission = permission = undefined
    } else if (event.type === 'received') {
      const { requestId, notification } = event.value
      if (foreground.receive(requestId, notification))
        for (const listener of received) listener(notification)
    } else if (event.type === 'pushRegistration') {
      completeRegistration?.(event.value)
      completeRegistration = registration = undefined
    } else if (event.type === 'pushToken') {
      for (const listener of tokens) listener(event.value)
    } else {
      for (const listener of responses) listener(event.value)
    }
  })
  listening = true
}

function subscribe<Value>(
  listeners: Set<(value: Value) => void>,
  listener: (value: Value) => void,
) {
  listen()
  listeners.add(listener)
  return {
    remove: () => {
      listeners.delete(listener)
    },
  }
}

export const Notifications: typeof unsupported = Object.freeze({
  ...unsupported,
  async getPermissions() {
    return command('getPermissions', null)
  },
  async requestPermissions() {
    listen()
    if (permission) return permission
    const pending = new Promise<NotificationPermissionResponse>((resolve) => {
      resolvePermission = resolve
    })
    permission = pending
    let requested = false
    try {
      requested = __peachCall('notificationsRequestPermission')
      if (requested) return pending
    } finally {
      if (!requested) resolvePermission = permission = undefined
    }
    return command('getPermissions', null)
  },
  async schedule({ identifier, content, trigger }: NotificationScheduleInput) {
    const id = identifier ?? crypto.randomUUID()
    const nativeTrigger: ScheduledNotification['trigger'] & { channelId?: string } =
      trigger?.type === 'date'
        ? { ...trigger, date: Number(trigger.date) }
        : {
            type: 'timeInterval',
            seconds: trigger?.seconds ?? 0,
            repeats: trigger?.repeats ?? false,
            channelId: trigger?.channelId,
          }
    if (nativeTrigger.type === 'date' && !Number.isFinite(nativeTrigger.date))
      throw new Error('Notifications.schedule requires a valid date')
    return command('schedule', {
      identifier: id,
      trigger: nativeTrigger,
      content: {
        title: content.title ?? null,
        subtitle: content.subtitle ?? null,
        body: content.body ?? null,
        data: content.data ?? {},
        sound: content.sound ?? true,
        badge: content.badge ?? null,
        categoryIdentifier: content.categoryIdentifier ?? null,
      },
    })
  },
  async getAllScheduled() {
    return command('getAllScheduled', null)
  },
  async cancelScheduled(identifier: string) {
    command('cancelScheduled', identifier)
  },
  async cancelAllScheduled() {
    command('cancelAllScheduled', null)
  },
  async getPresented() {
    return command('getPresented', null)
  },
  async dismiss(identifier: string) {
    command('dismiss', identifier)
  },
  async dismissAll() {
    command('dismissAll', null)
  },
  async setChannel(channelId, channel) {
    const value = command('setChannel', {
      channelId,
      channel: { ...channel, importance: toNativeImportance(channel.importance) },
    })
    return value && { ...value, importance: fromNativeImportance(value.importance) }
  },
  async getChannel(channelId) {
    const value = command('getChannel', channelId)
    return value && { ...value, importance: fromNativeImportance(value.importance) }
  },
  async getChannels() {
    return command('getChannels', null).map((value) => ({
      ...value,
      importance: fromNativeImportance(value.importance),
    }))
  },
  async deleteChannel(channelId) {
    command('deleteChannel', channelId)
  },
  getLastResponse() {
    return command('getLastResponse', null)
  },
  clearLastResponse() {
    command('clearLastResponse', null)
  },
  getPendingResponses() {
    return command('getPendingResponses', null)
  },
  acknowledgeResponse(identifier: string) {
    command('acknowledgeResponse', identifier)
  },
  addReceivedListener(listener) {
    return subscribe(received, listener)
  },
  addResponseReceivedListener(listener) {
    return subscribe(responses, listener)
  },
  addPushTokenListener(listener) {
    return subscribe(tokens, listener)
  },
  setHandler(handler: NotificationHandlerInput | null) {
    listen()
    foreground.setHandler(handler)
  },
  isPushAvailable: () => __peachCall('notificationsPushEnabled'),
  async getDevicePushToken() {
    listen()
    if (registration) return registration
    const pending = new Promise<DevicePushToken>((resolve, reject) => {
      completeRegistration = (value) => {
        if ('error' in value) reject(new Error(value.error))
        else resolve(value)
      }
    })
    registration = pending
    let requested = false
    try {
      requested = command('registerPush', null)
      if (requested) return pending
    } finally {
      if (!requested) completeRegistration = registration = undefined
    }
    throw new Error(
      'Enable Android push with native.app.notifications.push and android.googleServicesFile',
    )
  },
})
