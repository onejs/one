import { callAndroidService, callAndroidServiceSync } from '../androidService'
import { listenToDeviceService } from '../deviceService'
import { validateCancellation, validateDefinition, validateSubmission } from './validate'
import type { BackgroundTaskInvocation, PendingBackgroundTask } from './contracts'

export type {
  BackgroundTaskInvocation,
  BackgroundTaskKind,
  PendingBackgroundTask,
} from './contracts'

type BackgroundTaskHandler = (
  task: BackgroundTaskInvocation & { signal: AbortSignal },
) => Promise<void> | void

type TaskEvent = { launch: BackgroundTaskInvocation } | { expire: string }

const handlers = new Map<string, BackgroundTaskHandler>()
const running = new Map<string, AbortController>()
let removeListener: (() => void) | undefined

function complete(executionId: string, success: boolean) {
  callAndroidServiceSync('BackgroundTasks', 'complete', { executionId, success })
}

async function run(invocation: BackgroundTaskInvocation) {
  const handler = handlers.get(invocation.identifier)
  if (!handler) return complete(invocation.executionId, false)
  const controller = new AbortController()
  running.set(invocation.executionId, controller)
  try {
    await handler({ ...invocation, signal: controller.signal })
    complete(invocation.executionId, true)
  } catch {
    complete(invocation.executionId, false)
  } finally {
    running.delete(invocation.executionId)
  }
}

function listen() {
  if (removeListener) return
  const remove = listenToDeviceService(
    'BackgroundTasks',
    (event): event is TaskEvent =>
      typeof event === 'object' &&
      event !== null &&
      ('launch' in event || 'expire' in event),
    (event) => {
      if ('launch' in event) void run(event.launch)
      else running.get(event.expire)?.abort()
    },
  )
  removeListener = () => {
    remove()
    callAndroidServiceSync('BackgroundTasks', 'unlisten')
  }
  // replays runs that started before the handlers existed
  callAndroidServiceSync('BackgroundTasks', 'listen')
}

export const BackgroundTasks = Object.freeze({
  defineTask(identifier: string, handler: BackgroundTaskHandler): () => void {
    validateDefinition(identifier, handler)
    if (handlers.has(identifier))
      throw new Error(`BackgroundTasks.defineTask: ${identifier} is already defined`)
    handlers.set(identifier, handler)
    listen()
    return () => {
      if (handlers.get(identifier) !== handler) return
      handlers.delete(identifier)
      if (handlers.size) return
      removeListener?.()
      removeListener = undefined
    }
  },
  submit(
    identifier: string,
    options: {
      earliestBeginDateMs?: number
      requiresNetworkConnectivity?: boolean
      requiresExternalPower?: boolean
    } = {},
  ): Promise<void> {
    validateSubmission(identifier, options.earliestBeginDateMs)
    return callAndroidService('BackgroundTasks', 'submit', { identifier, ...options })
  },
  getPending: () =>
    callAndroidService<PendingBackgroundTask[]>('BackgroundTasks', 'getPending'),
  cancel(identifier: string): void {
    validateCancellation(identifier)
    callAndroidServiceSync('BackgroundTasks', 'cancel', { identifier })
  },
})
