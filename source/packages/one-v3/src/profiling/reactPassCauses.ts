const sources = [
  'useSyncExternalStore',
  'useState',
  'useReducer',
  'root.render',
  'other',
  'store consistency',
  'input',
  'flushSync',
  'useLayoutEffect',
]

export function reactPassCauses(causes: number): string[] {
  return sources.filter((_, bit) => causes & (1 << bit))
}
