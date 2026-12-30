import { requireNativeValue } from '@one/runtime/value/client'
import { commitHostMutation, type PeachInstance } from '@one/runtime/web/react-client'
import { resolveSpring, timelinePool } from '../platform/web/valueMath'
import { startItemEffect } from './itemMotion'
import { animationsFinished } from './primitives/transitions'
import { changeMotion, listChanges } from './virtualListPolicy'
import type { RowProjection, RowTransition } from './itemProjection'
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
  if (driver.kind === 'decay') throw new Error('a list layout cannot use a decay')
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

function writeIntent(node: PeachInstance, flags: number, values: readonly number[]) {
  const record = new Uint8Array(Float64Array.from(values).buffer)
  commitHostMutation(node, (commit) => commit.transitionListRow(node.node, flags, record))
}

function createBinding(
  getHost: () => PeachInstance | null,
  getPolicy: () => VirtualListMotion | undefined,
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
    transition(intent: RowTransition) {
      const node = getHost()
      if (!node) return
      resize = intent.resize
      const source = nativeLayoutDriver(
        changeMotion(getPolicy(), 'resize', resize)?.layout,
      )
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
      if (!getPolicy() && !resize) return Promise.resolve()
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
      const change = changeMotion(
        getPolicy(),
        kind,
        kind === 'resize' ? resize : undefined,
      )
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

type Binding = ReturnType<typeof createBinding>

export type ListProjectionManager = {
  sync(policy: VirtualListMotion | undefined): void
  row(key: string): RowProjection
  handle(event: PeachListProjectionEvent, node: PeachInstance, release?: () => void): void
  // the content whose rows just committed; drops the records of rows that left it
  commit(content: PeachInstance | null): void
  close(): void
}

export function createListProjectionManager(): ListProjectionManager {
  let content: PeachInstance | null = null
  let policy: VirtualListMotion | undefined
  const getPolicy = () => policy
  const byKey = new Map<string, Binding>()
  const findRow = (key: string): PeachInstance | null => {
    for (const child of content?.mounted ?? [])
      if (child.props.listKey === key) return child
    return null
  }
  const row = (key: string): Binding => {
    let binding = byKey.get(key)
    if (!binding) {
      binding = createBinding(() => findRow(key), getPolicy)
      byKey.set(key, binding)
    }
    return binding
  }
  return {
    sync(nextPolicy) {
      policy = nextPolicy
    },
    row,
    handle(event, node, release) {
      const key = node.props.listKey
      const binding =
        key !== undefined
          ? (byKey.get(key) ?? (policy ? row(key) : undefined))
          : undefined
      if (binding) binding.handle(event, release)
      else if (event.settled) release?.()
    },
    commit(next) {
      content = next
      if (!byKey.size) return
      const active = new Set<string>()
      for (const child of content?.mounted ?? []) {
        const key = child.props.listKey
        if (key !== undefined) active.add(key)
      }
      for (const [key, binding] of byKey) {
        if (active.has(key)) continue
        byKey.delete(key)
        binding.cancel()
        binding.settle()
      }
    },
    close() {
      for (const binding of byKey.values()) {
        binding.cancel()
        binding.settle()
      }
      byKey.clear()
      content = null
    },
  }
}
