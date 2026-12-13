const listeners = new Map<
  number,
  (name: string, payload: Record<string, unknown>) => boolean | void
>()

declare global {
  var peachTextInputEvent: (node: string, name: string, payload: string) => boolean | void
}

globalThis.peachTextInputEvent = (node, name, payload) =>
  listeners.get(Number(node))?.(name, JSON.parse(payload))

export function setTextInputListener(
  node: number,
  listener: (name: string, payload: Record<string, unknown>) => boolean | void,
) {
  listeners.set(node, listener)
}

export function clearTextInputListener(node: number) {
  listeners.delete(node)
}
