import { One } from 'one'

let presentations = 0
const listeners = new Set<() => void>()
export const snapshot = () => presentations
export function subscribe(listener: () => void) {
  listeners.add(listener)
  return () => listeners.delete(listener)
}

One.AppIntents.defineAction('fixture.echo', (text) => text ?? '')
One.AppIntents.defineAction('fixture.show', () => {
  presentations++
  for (const listener of listeners) listener()
  return String(presentations)
})
