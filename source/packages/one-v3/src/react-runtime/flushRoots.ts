import * as ReactDOM from 'react-dom'
import { joinReactDOM } from './reactDOM'
import { workDepth } from './reconciler'

type SyncRenderer = { flushSyncWork(): void }

const renderers = new Set<SyncRenderer>()

let ofOneItself = false

export function flushDOMEventWork() {
  for (const renderer of renderers) renderer.flushSyncWork()
}

export const hasReactDOMPriority = joinReactDOM(ReactDOM, () => {
  const isApps = !ofOneItself
  ofOneItself = false
  if (workDepth > 0) return isApps
  flushDOMEventWork()
  return false
})

// flushSync for One's own components. a popup closed inside an effect is drawn once that is over,
// and react-dom, which warns an app of such a call, says nothing of this one
export function flushDOMRoots<T>(work: () => T): T {
  try {
    return ReactDOM.flushSync(() => {
      const result = work()
      // an app's own flushSync inside `work` is over by now
      ofOneItself = true
      return result
    })
  } finally {
    ofOneItself = false
  }
}

export function registerDOMRenderer(renderer: SyncRenderer) {
  renderers.add(renderer)
  return () => {
    renderers.delete(renderer)
  }
}
