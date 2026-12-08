import { Urgent, type Lane } from './lanes'

export type RenderHook =
  | 'useState'
  | 'useReducer'
  | 'useSyncExternalStore'
  | 'useContext'
  | 'useLayoutEffect'
  | 'useDeferredValue'
  | 'useActionState'
  | 'useOptimistic'
  | 'useTransition'

export type RenderTrigger =
  | 'update'
  | 'input'
  | 'flushSync'
  | 'useLayoutEffect'
  | 'root.render'
  | 'context'
  | 'store consistency'
  | 'render'

export type RenderCause = {
  hook: RenderHook | null
  trigger: RenderTrigger
  interaction: boolean
}

export type ComponentReparent = {
  subtree: number
  previousParent: string
  nextParent: string
  keyChanged: boolean
}

export type ComponentRender = RenderCause & {
  name: string
  lane: Lane
  ms: number
  reparent?: ComponentReparent
}

export type RenderHighlight = {
  nodeId: number
  kind: 'sync' | 'slow' | 'transition'
  ms: number
  label: string
  // the host box holds children that bailed out, so only the container rendered
  container: boolean
}

export function renderKind(render: ComponentRender): RenderHighlight['kind'] {
  if (render.lane === Urgent) return 'sync'
  return render.ms > 4 ? 'slow' : 'transition'
}

export type RenderDiagnostics<I, C> = {
  active(): boolean
  interactionActive(container: C): boolean
  highlightNodeId?: (instance: I) => number | undefined
  highlightsEnabled?: () => boolean
  commit(container: C, renders: ComponentRender[], highlights: RenderHighlight[]): void
}

let inputDepth = 0

const discreteInputs = new Set([
  'beforeinput',
  'input',
  'change',
  'compositionstart',
  'compositionupdate',
  'compositionend',
  'click',
  'dblclick',
  'contextmenu',
  'keydown',
  'keyup',
  'pointerdown',
  'pointerup',
  'mousedown',
  'mouseup',
  'touchstart',
  'touchend',
  'submit',
  'reset',
])

const otherInputs = new Set([
  'auxclick',
  'copy',
  'cut',
  'drag',
  'dragend',
  'dragenter',
  'dragexit',
  'dragleave',
  'dragover',
  'dragstart',
  'drop',
  'focusin',
  'focusout',
  'keypress',
  'mouseenter',
  'mouseleave',
  'mousemove',
  'mouseout',
  'mouseover',
  'paste',
  'pointercancel',
  'pointerenter',
  'pointerleave',
  'pointermove',
  'pointerout',
  'pointerover',
  'scroll',
  'scrollend',
  'select',
  'selectstart',
  'touchcancel',
  'touchmove',
  'wheel',
])

export function isInputEventType(type: string) {
  return discreteInputs.has(type) || otherInputs.has(type)
}

export function isDiscreteInputEvent(event: { type: string; isTrusted: boolean }) {
  return event.isTrusted && discreteInputs.has(event.type)
}

export function runWithInput<T>(work: () => T): T {
  inputDepth++
  try {
    return work()
  } finally {
    inputDepth--
  }
}

export function isInputActive() {
  return inputDepth !== 0
}
