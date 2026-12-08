import { createContext } from 'react'
import type { ItemTransitionProps } from './virtualListTypes'

export type RowTransition = Pick<ItemTransitionProps, 'anchor' | 'resize'>
export type RowProjection = {
  transition(intent: RowTransition): void
  ownResize(): () => void
  afterProjection(untilRemoved: AbortSignal): PromiseLike<void>
}

export const ItemProjection = createContext<RowProjection | null>(null)
