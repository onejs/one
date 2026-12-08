import { observeNativeHandle } from '@one/runtime/native/native-handle-observer'
import { useEffect, useLayoutEffect, useRef, type RefObject } from 'react'
import { borrowSDKHandle } from './sdk/wire'
import type {
  UINavigationController,
  UISheetPresentationController,
  UIViewController,
} from '../../native/apple/sdk/ios-types/UIKit'

export type NativeHandleLeases = Readonly<Record<string, string>>

export type NativeHandleCallback<T> = (handle: T | null) => void

export type IOSScreenHandles = Readonly<{
  viewController: UIViewController
  navigationController: UINavigationController | null
  presentationController: UISheetPresentationController | null
}>

function required(leases: NativeHandleLeases, name: string) {
  const lease = leases[name]
  if (lease === undefined) throw new Error(`the host lent no ${name}`)
  return lease
}

function borrowHandle<T>(leases: NativeHandleLeases) {
  return borrowSDKHandle<T>(required(leases, 'handle'))
}

export async function borrowScreenHandles(
  leases: NativeHandleLeases,
): Promise<IOSScreenHandles | null> {
  const optional = <T>(name: string) => {
    const lease = leases[name]
    return lease === undefined ? null : borrowSDKHandle<T>(lease)
  }
  const [viewController, navigationController, presentationController] =
    await Promise.all([
      borrowSDKHandle<UIViewController>(required(leases, 'viewController')),
      optional<UINavigationController>('navigationController'),
      optional<UISheetPresentationController>('presentationController'),
    ])
  return viewController
    ? { viewController, navigationController, presentationController }
    : null
}

// delivers the host's borrowed One.SDK objects once per identity change: the value
// after native mount, then null when the host releases it or the owner unmounts. the
// latest callback receives later changes without re-acquiring.
export function useNativeHandles<T>(
  source: RefObject<{ node: number } | null> | string,
  callback: NativeHandleCallback<T> | undefined,
  borrow: (leases: NativeHandleLeases) => Promise<T | null>,
) {
  const latest = useRef(callback)
  useLayoutEffect(() => {
    latest.current = callback
  }, [callback])
  const observing = callback !== undefined
  useEffect(() => {
    if (!observing) return
    const slot: { generation: number; receiver?: NativeHandleCallback<T> } = {
      generation: 0,
    }
    const release = () => {
      const { receiver } = slot
      slot.receiver = undefined
      receiver?.(null)
    }
    const changed = (leases: NativeHandleLeases | null) => {
      const current = slot.generation + 1
      slot.generation = current
      if (leases === null) return release()
      borrow(leases).then(
        (handle) => {
          if (current !== slot.generation) return
          if (handle === null) return release()
          const next = latest.current
          if (slot.receiver !== next) release()
          slot.receiver = next
          next?.(handle)
        },
        (error: unknown) => {
          if (current === slot.generation) throw error
        },
      )
    }
    let stop: (() => void) | undefined
    if (typeof source === 'string') {
      if (source) changed({ handle: source })
    } else {
      const node = source.current?.node
      if (node !== undefined) stop = observeNativeHandle(node, changed)
    }
    return () => {
      slot.generation += 1
      stop?.()
      release()
    }
  }, [source, observing, borrow])
}

export function useNativeHandle<T>(
  host: RefObject<{ node: number } | null>,
  callback: NativeHandleCallback<T> | undefined,
) {
  useNativeHandles(host, callback, borrowHandle<T>)
}

export function useNativeHandleLease<T>(
  lease: string,
  callback: NativeHandleCallback<T> | undefined,
) {
  useNativeHandles(lease, callback, borrowHandle<T>)
}
