import { hintDispatcher, type HintDispatcher } from './resourceHints'

type DOMInternals = { d: HintDispatcher & { f: () => boolean }; p: number }

const DiscreteEventPriority = 2

function isDOMInternals(value: unknown): value is DOMInternals {
  return (
    typeof value === 'object' &&
    value !== null &&
    'd' in value &&
    typeof value.d === 'object' &&
    value.d !== null &&
    'f' in value.d &&
    typeof value.d.f === 'function' &&
    'p' in value &&
    typeof value.p === 'number'
  )
}

// React DOM 19.3 chains each renderer's flush and warns if one is rendering.
export function joinReactDOM(reactDOM: object, flush: () => boolean) {
  const internals: unknown = Reflect.get(
    reactDOM,
    '__DOM_INTERNALS_DO_NOT_USE_OR_WARN_USERS_THEY_CANNOT_UPGRADE',
  )
  if (!isDOMInternals(internals))
    throw new Error('One React runtime requires React DOM 19.3 internals')
  const next = internals.d
  internals.d = {
    ...next,
    ...hintDispatcher(next),
    f() {
      const wasRendering = next.f()
      return flush() || wasRendering
    },
  }
  return () => internals.p === DiscreteEventPriority
}
