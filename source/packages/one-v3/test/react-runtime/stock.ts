import { createContext } from 'react'
import Reconciler from 'react-reconciler'
import {
  ConcurrentRoot,
  DefaultEventPriority,
  NoEventPriority,
} from 'react-reconciler/constants.js'
import { memoryHost, type MemoryContainer } from './memory'
import type { ReactNode } from 'react'

const transitionContext = createContext(null)
function isRendererContext(value: object): value is Reconciler.ReactContext<null> {
  return '_currentValue' in value && '_currentValue2' in value && '_threadCount' in value
}
if (!isRendererContext(transitionContext))
  throw new Error('missing React renderer context')

let priority = NoEventPriority
const reconciler = Reconciler({
  ...memoryHost,
  rendererPackageName: 'one-react-runtime-comparison',
  rendererVersion: '19.3.0',
  extraDevToolsConfig: null,
  supportsMutation: true,
  supportsPersistence: false,
  supportsHydration: false,
  isPrimaryRenderer: false,
  noTimeout: -1,
  scheduleTimeout: (fn, delay) => setTimeout(fn, delay),
  cancelTimeout: (id) => clearTimeout(id),
  supportsMicrotasks: true,
  scheduleMicrotask: queueMicrotask,
  bindToConsole: (method, args) =>
    Function.prototype.bind.call(Reflect.get(console, method), console, ...args),
  NotPendingTransition: null,
  HostTransitionContext: transitionContext,
  getCurrentUpdatePriority: () => priority,
  setCurrentUpdatePriority(next) {
    priority = next
  },
  resolveUpdatePriority: () => priority || DefaultEventPriority,
  getInstanceFromNode: () => null,
  getInstanceFromScope: () => null,
  getPublicInstance: memoryHost.getPublicInstance,
  shouldAttemptEagerTransition: () => false,
  trackSchedulerEvent() {},
  resolveEventType: () => null,
  resolveEventTimeStamp: () => -1,
  maySuspendCommit: () => false,
  maySuspendCommitOnUpdate: () => false,
  maySuspendCommitInSyncRender: () => false,
  preloadInstance: () => true,
  startSuspendingCommit: () => null,
  suspendInstance() {},
  suspendOnActiveViewTransition() {},
  waitForCommitToBeReady: () => null,
  getSuspendedCommitReason: () => null,
  resetFormInstance() {},
  requestPostPaintCallback() {},
  appendInitialChild: memoryHost.appendChild,
  finalizeInitialChildren: () => false,
  clearContainer(container) {
    container.children.length = 0
  },
  detachDeletedInstance() {},
  preparePortalMount() {},
  prepareScopeUpdate() {},
  beforeActiveInstanceBlur() {},
  afterActiveInstanceBlur() {},
})

export function createStockRoot(container: MemoryContainer) {
  const root = reconciler.createContainer(
    container,
    ConcurrentRoot,
    null,
    false,
    null,
    '',
    (error) => {
      throw error
    },
    () => {},
    (error) => {
      throw error
    },
    () => {},
    null,
  )
  return {
    render: (children: ReactNode) =>
      reconciler.updateContainer(children, root, null, null),
    flush: <T>(work: () => T) => reconciler.flushSyncFromReconciler(work),
    portal: (children: ReactNode, target: MemoryContainer, key?: string) =>
      reconciler.createPortal(children, target, null, key ?? null),
    flushEffects: () => reconciler.flushPassiveEffects(),
  }
}
