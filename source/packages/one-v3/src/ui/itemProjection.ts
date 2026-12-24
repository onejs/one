import { createContext, useContext } from 'react'
import type { ItemTransitionProps } from './virtualListTypes'

export type RowTransition = Pick<ItemTransitionProps, 'anchor' | 'resize'>
export type RowProjection = {
  transition(intent: RowTransition): void
  ownResize(): () => void
  afterProjection(untilRemoved: AbortSignal): PromiseLike<void>
}

export const ItemProjection = createContext<RowProjection | null>(null)
export const RowKeyContext = createContext<string | null>(null)
export const ListRowProjection = createContext<
  ((key: string) => RowProjection | null) | null
>(null)

export function useRowProjection(): RowProjection | null {
  const direct = useContext(ItemProjection)
  const rowKey = useContext(RowKeyContext)
  const lookup = useContext(ListRowProjection)
  return direct ?? (rowKey !== null && lookup ? lookup(rowKey) : null)
}
