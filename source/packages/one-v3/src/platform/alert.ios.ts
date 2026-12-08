export type AlertAction = {
  id: string
  label: string
  role?: 'cancel' | 'destructive'
  preferred?: boolean
}

export type AlertInput = {
  kind: 'plain-text' | 'secure-text' | 'login-password'
  initialValue?: string
  keyboardType?: string
}

export type AlertOptions = {
  title: string
  message?: string
  actions?: readonly AlertAction[]
  input?: AlertInput
}

type AlertResponse = readonly [
  id: string,
  value?: string | { login: string; password: string },
]

const active = new Map<number, (response: AlertResponse) => void>()
let nextID = 0

declare global {
  function __peachCall(op: 'presentAppleAlert', request: number, options: string): boolean
  var peachAppleAlertResult: (request: number, response: AlertResponse) => void
}

globalThis.peachAppleAlertResult = (request, response) => {
  const finish = active.get(request)
  active.delete(request)
  finish?.(response)
}

export function presentAlert({
  title,
  message,
  actions,
  input,
}: AlertOptions): Promise<AlertResponse> {
  return new Promise((resolve, reject) => {
    const id = ++nextID
    const options = JSON.stringify({
      title,
      message,
      type: input?.kind,
      defaultValue: input?.initialValue,
      keyboardType: input?.keyboardType,
      buttons: actions?.map(({ id, label }) => ({ [id]: label })),
      cancelButtonKey: actions?.find(({ role }) => role === 'cancel')?.id,
      destructiveButtonKey: actions?.find(({ role }) => role === 'destructive')?.id,
      preferredButtonKey: actions?.find(({ preferred }) => preferred)?.id,
    })
    active.set(id, resolve)
    if (!__peachCall('presentAppleAlert', id, options)) {
      active.delete(id)
      reject(new Error('The iOS alert has no presenting window'))
    }
  })
}
