type RenderErrorListener = (error: unknown, caught: boolean) => void

declare global {
  var __oneRenderErrorListeners: Set<RenderErrorListener> | undefined
}

// global because a host and the app it runs each bundle their own copy of this module
const listeners = () => (globalThis.__oneRenderErrorListeners ??= new Set())

export function onReactRenderError(listener: RenderErrorListener) {
  const current = listeners()
  current.add(listener)
  return () => void current.delete(listener)
}

export function notifyReactRenderError(error: unknown, caught: boolean) {
  for (const listener of listeners()) listener(error, caught)
}

export function reportReactRenderError(error: unknown, caught: boolean) {
  notifyReactRenderError(error, caught)
  console.error(error)
}
