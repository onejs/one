export type AppleAlertResponse = readonly [
  id: string,
  value?: string | { login: string; password: string },
]

const active = new Map<number, (response: AppleAlertResponse) => void>()
let nextID = 0

declare global {
  function __peachCall(op: 'presentAppleAlert', request: number, options: string): boolean
  var peachAppleAlertResult: (request: number, response: AppleAlertResponse) => void
}

globalThis.peachAppleAlertResult = (request, response) => {
  const finish = active.get(request)
  active.delete(request)
  finish?.(response)
}

// options as apple_alert_options.h reads them, React Native's alertWithArgs record;
// false when no window can present it
export function presentAppleAlert(
  options: object,
  finish: (response: AppleAlertResponse) => void,
) {
  const id = ++nextID
  active.set(id, finish)
  const presented = __peachCall('presentAppleAlert', id, JSON.stringify(options))
  if (!presented) active.delete(id)
  return presented
}
