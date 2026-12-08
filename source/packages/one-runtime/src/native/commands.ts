import type { PeachInstance } from '../web/react-client'

type Handlers = Record<string, (...args: unknown[]) => void>

const hosts = new Map<number, Handlers>()

export function dispatchNativeCommand(node: number, command: string, args: unknown[]) {
  const handler = hosts.get(node)?.[command]
  if (!handler) return false
  handler(...args)
  return true
}

// a native component's host registers the commands its node answers
export function registerCommands(node: number, handlers: Handlers) {
  hosts.set(node, handlers)
  return () => {
    if (hosts.get(node) === handlers) hosts.delete(node)
  }
}

// codegenNativeCommands dispatches through the renderer to the host component; here the
// renderer's host instance names its core node
export default function codegenNativeCommands(options: {
  supportedCommands: readonly string[]
}) {
  return Object.fromEntries(
    options.supportedCommands.map((command) => [
      command,
      (ref: PeachInstance | null, ...args: unknown[]) => {
        if (!ref || !dispatchNativeCommand(ref.node, command, args))
          throw new Error(`native command ${command} has no core host`)
      },
    ]),
  )
}
