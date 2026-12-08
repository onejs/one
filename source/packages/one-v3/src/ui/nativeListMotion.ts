import { requireNativeValue } from '@one/runtime/value/client'
import { commitHostMutation, type PeachInstance } from '@one/runtime/web/react-client'
import {
  createContext,
  createElement,
  useContext,
  useLayoutEffect,
  useState,
  type ReactNode,
} from 'react'
import { resolveSpring, timelinePool } from '../platform/web/valueMath'
import { startItemEffect } from './itemMotion'
import { ItemProjection, type RowTransition } from './itemProjection'
import { animationsFinished } from './primitives/transitions'
import { changeMotion, listChanges } from './virtualListPolicy'
import type { LayoutDriver, VirtualListMotion } from './virtualListTypes'
import type { PeachListProjectionEvent } from '@one/runtime/web/coreContract'

export function nativeLayoutDriver(driver: LayoutDriver | null | undefined) {
  if (!driver) return undefined
  if (typeof driver === 'function') return [6]
  if (driver.kind === 'timeline') return [5, ...timelinePool(driver, 0)]
  if (driver.kind === 'timing') {
    const { duration, easing = [0, 0, 1, 1] } = driver.config
    return [1, 0, 0, 1, duration, ...easing, 0]
  }
  const { stiffness, damping, mass, durationMs, velocity } = resolveSpring(
    0,
    1,
    driver.config,
  )
  return [0, 0, 0, 1, stiffness, damping, mass, velocity, durationMs, 0]
}

export function nativeListMotion(motion: VirtualListMotion | undefined) {
  return motion
    ? listChanges.map((change) => {
        const policy = changeMotion(motion, change)
        return {
          source: nativeLayoutDriver(policy?.layout),
          observe: Boolean(policy?.animate || typeof policy?.layout === 'function'),
        }
      })
    : undefined
}

type Projection = {
  handle(event: PeachListProjectionEvent, release?: () => void): void
}
const projections = new WeakMap<PeachInstance, Projection>()

function writeIntent(node: PeachInstance, flags: number, values: readonly number[]) {
  const record = new Uint8Array(Float64Array.from(values).buffer)
  commitHostMutation(node, (commit) => commit.transitionListRow(node.node, flags, record))
}

export function handleNativeListProjection(
  event: PeachListProjectionEvent,
  node: PeachInstance,
  release?: () => void,
) {
  const projection = projections.get(node)
  if (projection) projection.handle(event, release)
  else if (event.settled) release?.()
}

function createBinding(
  getHost: () => PeachInstance | null,
  policy: VirtualListMotion | undefined,
) {
  let resize: RowTransition['resize']
  let run:
    | {
        id: number
        controller: AbortController
        effect?: Promise<unknown>
        releaseValue?: () => void
      }
    | undefined
  const waiters = new Set<() => void>()
  const settle = () => {
    for (const resolve of waiters) resolve()
    waiters.clear()
  }
  const cancel = () => {
    run?.controller.abort()
    run?.releaseValue?.()
    run = undefined
  }
  return {
    cancel,
    settle,
    setPolicy(next: VirtualListMotion | undefined) {
      policy = next
    },
    transition(intent: RowTransition) {
      const node = getHost()
      if (!node) return
      resize = intent.resize
      const source = nativeLayoutDriver(changeMotion(policy, 'resize', resize)?.layout)
      const flags =
        (intent.anchor === 'preserve' ? 1 : intent.anchor === 'reveal' ? 2 : 0) |
        (resize !== undefined ? 4 : 0) |
        8
      writeIntent(node, flags, source ?? [-1])
    },
    ownResize() {
      let live = true
      let node: PeachInstance | null = null
      const register = () => {
        if (!live) return
        node = getHost()
        if (node) writeIntent(node, 64, [1])
      }
      if (getHost()) register()
      else queueMicrotask(register)
      return () => {
        live = false
        if (node?.isConnected) writeIntent(node, 64, [0])
      }
    },
    afterProjection(untilRemoved: AbortSignal) {
      const node = getHost()
      if (node) {
        writeIntent(node, 128, [1])
        untilRemoved.addEventListener(
          'abort',
          () => {
            if (node.isConnected) writeIntent(node, 128, [0])
          },
          { once: true },
        )
      }
      if (!policy && !resize) return Promise.resolve()
      return new Promise<void>((resolve) => {
        waiters.add(resolve)
        requestAnimationFrame(() =>
          requestAnimationFrame(() => {
            if (!run) settle()
          }),
        )
      })
    },
    handle(event: PeachListProjectionEvent, release?: () => void) {
      const node = getHost()
      if (!node) return
      if (event.settled) {
        const completed = run
        if (!completed || completed.id !== event.run) return
        completed.releaseValue?.()
        completed.releaseValue = undefined
        void Promise.resolve(completed.effect)
          .catch(() => {})
          .then(() => {
            if (run !== completed) return
            cancel()
            settle()
            release?.()
          })
        return
      }
      cancel()
      const kind = listChanges[event.change]
      const controller = new AbortController()
      const current: NonNullable<typeof run> = { id: event.run, controller }
      run = current
      if (!kind) return
      const change = changeMotion(policy, kind, kind === 'resize' ? resize : undefined)
      if (kind === 'resize') resize = undefined
      const element = node.firstElementChild
      if (element instanceof HTMLElement) {
        if (kind === 'remove') {
          element.setAttribute('data-exiting', '')
          element.setAttribute('inert', '')
          controller.signal.addEventListener(
            'abort',
            () => {
              element.removeAttribute('data-exiting')
              element.removeAttribute('inert')
            },
            { once: true },
          )
        }
        current.effect = Promise.allSettled([
          startItemEffect(change?.animate, element, controller.signal),
          kind === 'remove' ? animationsFinished(element) : undefined,
        ])
      }
      if (typeof change?.layout === 'function') {
        const { progress, finished } = change.layout(controller.signal)
        const value = requireNativeValue(progress)
        const core = node.container.core
        const { id } = value.attach(core)
        current.releaseValue = () => value.detach(core)
        writeIntent(node, 16, [current.id, Number(id & 0xffffffffn), Number(id >> 32n)])
        void Promise.resolve(finished)
          .catch(() => {})
          .then(() => {
            if (run === current && node.isConnected) writeIntent(node, 32, [current.id])
          })
      }
    },
  }
}

export const NativeListMotionPolicy = createContext<VirtualListMotion | undefined>(
  undefined,
)

export function NativeListMotionRow({
  children,
  getHost,
}: {
  children: ReactNode
  getHost: () => PeachInstance | null
}) {
  const motion = useContext(NativeListMotionPolicy)
  const [binding] = useState(() => createBinding(getHost, motion))
  useLayoutEffect(() => binding.setPolicy(motion), [binding, motion])
  useLayoutEffect(() => {
    let active = true
    let node: PeachInstance | null = null
    const register = () => {
      if (!active) return
      node = getHost()
      if (node) projections.set(node, binding)
    }
    if (getHost()) register()
    else queueMicrotask(register)
    return () => {
      active = false
      if (node) projections.delete(node)
      binding.cancel()
      binding.settle()
    }
  }, [getHost, binding])
  return createElement(ItemProjection, { value: binding }, children)
}
