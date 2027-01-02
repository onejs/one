import {
  presentAppleAlert,
  type AppleAlertResponse,
} from '@one/runtime/one/apple-alert.ios'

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

export function presentAlert({
  title,
  message,
  actions,
  input,
}: AlertOptions): Promise<AppleAlertResponse> {
  return new Promise((resolve, reject) => {
    const options = {
      title,
      message,
      type: input?.kind,
      defaultValue: input?.initialValue,
      keyboardType: input?.keyboardType,
      buttons: actions?.map(({ id, label }) => ({ [id]: label })),
      cancelButtonKey: actions?.find(({ role }) => role === 'cancel')?.id,
      destructiveButtonKey: actions?.find(({ role }) => role === 'destructive')?.id,
      preferredButtonKey: actions?.find(({ preferred }) => preferred)?.id,
    }
    if (!presentAppleAlert(options, resolve))
      reject(new Error('The iOS alert has no presenting window'))
  })
}
