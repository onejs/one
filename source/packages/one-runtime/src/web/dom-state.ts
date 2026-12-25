import { pseudoStates } from '../core/web/pcssContract'
import type { PeachCore, PeachNode, PeachSurface } from './coreContract'

const DISABLED = 1 << pseudoStates.indexOf('disabled')

// a form control's own disabled attribute, or a disabled fieldset or optgroup
// around it, as the core's cascade decides :disabled
export function domDisabled(instance: {
  node: number
  dom?: { props: { disabled?: boolean } }
  container: {
    nativeCSS?: object
    core: { cssReadState?(node: number): number }
  }
}) {
  const { container } = instance
  if (!container.nativeCSS || !container.core.cssReadState)
    return !!instance.dom?.props.disabled
  return !!(container.core.cssReadState(instance.node) & DISABLED)
}

export type DOMStateChange = { node: PeachNode; set: number; clear: number }
type StateContainer = {
  core: Pick<PeachCore, 'begin' | 'cssState'>
  surface: PeachSurface
  nodes: ReadonlyMap<PeachNode, unknown>
  stateChanges?: DOMStateChange[]
}

// the pseudo-classes in `states` that a node matches, or no longer does
export function setDOMState(
  container: StateContainer,
  node: PeachNode,
  states: number,
  matches: boolean,
) {
  const set = matches ? states : 0
  const clear = matches ? 0 : states
  if (container.stateChanges) container.stateChanges.push({ node, set, clear })
  else container.core.cssState?.(container.surface, node, set, clear)
}

// what `write` changes reaches the core in one transaction: outside one, each change
// restyles and lays out the page before the next
export function batchDOMStates(container: StateContainer, write: () => void) {
  const { core, surface, nodes, stateChanges: outer } = container
  const changes: DOMStateChange[] = (container.stateChanges = [])
  try {
    write()
  } finally {
    container.stateChanges = outer
    if (changes.length) {
      const txn = core.begin(surface)
      try {
        for (const { node, set, clear } of changes)
          if (nodes.has(node)) core.cssState?.(surface, node, set, clear)
        txn.commit()
      } catch (error) {
        txn.abandon()
        throw error
      }
    }
  }
}
