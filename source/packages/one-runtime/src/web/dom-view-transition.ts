import { DOMList } from '../core/web/dom-list'
import { PeachRange, type PeachSelection } from '../core/web/dom-selection'
import type { EventTarget } from './dom-event-target'
import type { PeachInstance } from './react-client'

export const enum ViewTransitionStage {
  CaptureOld = 1,
  CaptureNew,
  Skip,
}

export type PeachViewTransition = {
  ready: Promise<void>
  updateCallbackDone: Promise<void>
  finished: Promise<void>
  skipTransition(): void
}

type UpdateCallback = () => unknown
export type ViewTransitionUpdate =
  | UpdateCallback
  | { update?: UpdateCallback; types?: string[] }

export type PeachDocument = EventTarget & {
  readonly defaultView: object
  startViewTransition(update?: ViewTransitionUpdate): PeachViewTransition
  getSelection(): PeachSelection
  createRange(): PeachRange
  querySelector(selector: string): PeachInstance | null
  querySelectorAll(selector: string): DOMList<PeachInstance>
}

type Capture = (
  stage: ViewTransitionStage,
  onFinish?: () => void,
  types?: readonly string[],
) => number | boolean
const pendingUpdates = new Set<PeachViewTransition>()
export const hasPendingViewTransitionUpdate = () => pendingUpdates.size !== 0

function completion() {
  let resolve!: () => void
  let reject!: (reason: unknown) => void
  const promise = new Promise<void>((done, fail) => {
    resolve = done
    reject = fail
  })
  return { promise, resolve, reject }
}

export function createViewTransitions(
  capture: Capture,
  runUpdate: (update: UpdateCallback) => unknown,
  flush: () => void = () => {},
) {
  let active: PeachViewTransition | undefined
  return {
    skip: () => active?.skipTransition(),
    startViewTransition(options?: ViewTransitionUpdate): PeachViewTransition {
      const update = typeof options === 'function' ? options : options?.update
      const types =
        typeof options === 'object' && options?.types?.length ? options.types : undefined
      active?.skipTransition()
      const ready = completion(),
        updated = completion(),
        finished = completion()
      void ready.promise.catch(() => {})
      void updated.promise.catch(() => {})
      let skipped = false
      let timer: ReturnType<typeof setTimeout> | undefined
      const transition: PeachViewTransition = {
        ready: ready.promise,
        updateCallbackDone: updated.promise,
        finished: finished.promise,
        skipTransition() {
          if (skipped || active !== transition) return
          skipped = true
          pendingUpdates.delete(transition)
          if (timer !== undefined) clearTimeout(timer)
          capture(ViewTransitionStage.Skip)
          active = undefined
          ready.reject(
            Object.assign(new Error('The view transition was skipped'), {
              name: 'AbortError',
            }),
          )
          void updated.promise.then(finished.resolve, finished.reject)
        },
      }
      active = transition
      flush()
      if (capture(ViewTransitionStage.CaptureOld)) pendingUpdates.add(transition)
      else transition.skipTransition()
      void Promise.resolve()
        .then(() => update && runUpdate(update))
        .then(() => {
          flush()
          pendingUpdates.delete(transition)
          updated.resolve()
          if (skipped) return
          const finish = () => {
            if (active !== transition) return
            active = undefined
            finished.resolve()
          }
          const result = capture(ViewTransitionStage.CaptureNew, finish, types)
          if (!result) return transition.skipTransition()
          ready.resolve()
          if (typeof result === 'number') timer = setTimeout(finish, result)
        })
        .catch((error: unknown) => {
          updated.reject(error)
          ready.reject(error)
          finished.reject(error)
          transition.skipTransition()
        })
      return transition
    },
  }
}

export function createPeachDocument(
  capture: Capture,
  runUpdate: (update: UpdateCallback) => unknown,
  flush: () => void,
  selection: PeachSelection,
  events: EventTarget,
  defaultView: () => object,
  select: (selector: string) => PeachInstance[],
): { document: PeachDocument; skip: () => void } {
  const { startViewTransition, skip } = createViewTransitions(capture, runUpdate, flush)
  return {
    document: {
      // events bubble through the shared document, even with a window per root
      addEventListener: events.addEventListener.bind(events),
      removeEventListener: events.removeEventListener.bind(events),
      dispatchEvent: events.dispatchEvent.bind(events),
      get defaultView() {
        return defaultView()
      },
      getSelection: () => selection,
      createRange: () => new PeachRange(),
      querySelector: (selector) => select(selector)[0] ?? null,
      querySelectorAll: (selector) => new DOMList(select(selector)),
      startViewTransition,
    },
    skip,
  }
}
