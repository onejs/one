import { flushSync as flushReactDOM } from 'react-dom'

type SyncRenderer = { flushSync<T>(work: () => T): T; flushSyncWork(): void }

const renderers = new Set<SyncRenderer>()

export function flushDOMEventWork() {
  for (const renderer of renderers) renderer.flushSyncWork()
}

// One's DOM roots render through One's renderer, which react-dom's flushSync never
// reaches; this commits their updates from `work`, and any react-dom root's, before returning
export function flushDOMRoots<T>(work: () => T): T {
  let run = work
  for (const renderer of renderers) {
    const inner = run
    run = () => renderer.flushSync(inner)
  }
  return flushReactDOM(run)
}

export function registerDOMRenderer(renderer: SyncRenderer) {
  renderers.add(renderer)
  return () => {
    renderers.delete(renderer)
  }
}
