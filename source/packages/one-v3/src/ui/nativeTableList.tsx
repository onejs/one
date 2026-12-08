import type { VirtualListProps } from './virtualListTypes'
import type { ReactNode } from 'react'

type NativeTableListProps<T> = VirtualListProps<T> & {
  windowed?: boolean
  scrollEnabled?: boolean
}

export function NativeTableList<T>(_props: NativeTableListProps<T>): ReactNode {
  return null
}
