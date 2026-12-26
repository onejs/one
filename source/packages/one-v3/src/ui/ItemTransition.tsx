import { useInsertionEffect, useLayoutEffect, useRef } from 'react'
import { useRowProjection } from './itemProjection'
import type { ItemTransitionProps } from './virtualListTypes'

const platform = process.env.VXRN_PLATFORM
const useCommit =
  platform === 'ios' ||
  platform === 'macos' ||
  platform === 'android' ||
  platform === 'linux' ||
  platform === 'windows'
    ? useInsertionEffect
    : useLayoutEffect

export function ItemTransition({
  layoutKey,
  anchor,
  resize,
  children,
}: ItemTransitionProps) {
  const row = useRowProjection()
  const committed = useRef(layoutKey)
  useCommit(() => {
    if (Object.is(committed.current, layoutKey)) return
    committed.current = layoutKey
    row?.transition({ anchor, resize })
  }, [row, layoutKey, anchor, resize])
  useLayoutEffect(() => {
    if (resize === null) return row?.ownResize()
  }, [row, resize])
  return children
}
