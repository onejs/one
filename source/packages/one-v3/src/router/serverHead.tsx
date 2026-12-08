import { createContext, useContext, useId, type ReactElement } from 'react'

export type ServerHeadInsertionCallback = () => ReactElement

export const ServerHeadInsertions = createContext<
  Map<string, ServerHeadInsertionCallback> | undefined
>(undefined)

export function useServerHeadInsertion(callback: ServerHeadInsertionCallback) {
  const id = useId()
  useContext(ServerHeadInsertions)?.set(id, callback)
}
