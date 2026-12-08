import { createContext, use, useLayoutEffect, useRef, useSyncExternalStore } from 'react'
import {
  readCommand,
  readShortcutText,
  readCommandRevision,
  removeCommandHandler,
  runCommand,
  setCommandHandler,
  subscribeCommands,
  type CommandOptions,
} from './runtime'

export const CommandWindow = /* @__PURE__ */ createContext('main')

export function useCommand(id: string, run: () => unknown, options: CommandOptions = {}) {
  const window = use(CommandWindow)
  const { scope, enabled, checked } = options
  const token = useRef({})
  const latest = useRef(run)
  useLayoutEffect(() => {
    latest.current = run
  })
  useLayoutEffect(() => {
    const key = token.current
    setCommandHandler(id, key, window, {
      scope,
      enabled,
      checked,
      run: () => latest.current(),
    })
    return () => removeCommandHandler(id, key)
  }, [id, window, scope, enabled, checked])
}

export function useCommandState(id: string | undefined, target?: Element | null) {
  const revision = useSyncExternalStore(subscribeCommands, readCommandRevision, () => 0)
  const window = use(CommandWindow)
  return id && revision ? readCommand(id, window, target) : undefined
}

export function useCommandAction() {
  const window = use(CommandWindow)
  return (id: string, target?: Element | null) => runCommand(id, window, target)
}

// the command's shortcut as this platform's menus print it (⌘↩, Ctrl+Enter); undefined while
// hydrating so server and client markup agree
export function useCommandShortcut(id: string) {
  const revision = useSyncExternalStore(subscribeCommands, readCommandRevision, () => 0)
  const window = use(CommandWindow)
  const shortcut = revision ? readCommand(id, window)?.shortcut : undefined
  return shortcut && readShortcutText(shortcut)
}
