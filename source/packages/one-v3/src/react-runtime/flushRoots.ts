import * as ReactDOM from 'react-dom'
import { joinReactDOM } from './reactDOM'
import { workDepth } from './reconciler'

type SyncRenderer = { flushSyncWork(): true | undefined }

const renderers = new Set<SyncRenderer>()

let internalFlush = false

export function flushDOMEventWork() {
  // a layout effect can schedule urgent work on a root already visited
  let didWork
  do {
    didWork = false
    for (const renderer of renderers) if (renderer.flushSyncWork()) didWork = true
  } while (didWork && renderers.size > 1)
}

export const hasReactDOMPriority = joinReactDOM(ReactDOM, () => {
  const warn = !internalFlush
  internalFlush = false
  if (workDepth > 0) return warn
  flushDOMEventWork()
  return false
})

// a popup closing during an effect waits for it to finish without warning the app
export function flushDOMRoots<T>(work: () => T): T {
  try {
    return ReactDOM.flushSync(() => {
      const result = work()
      // nested flushSync calls inside work still get React's warning
      internalFlush = true
      return result
    })
  } finally {
    internalFlush = false
  }
}

export function registerDOMRenderer(renderer: SyncRenderer) {
  renderers.add(renderer)
  return () => {
    renderers.delete(renderer)
  }
}
