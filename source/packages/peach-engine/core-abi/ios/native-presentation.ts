type ShareOptions = {
  message?: string
  url?: string
  subject?: string
  excludedActivityTypes?: readonly string[]
  anchor?: number
  tintColor?: unknown
}
type ActionSheetOptions = {
  title?: string
  message?: string
  options: readonly string[]
  cancelButtonIndex?: number
  destructiveButtonIndex?: number | readonly number[]
  disabledButtonIndices?: readonly number[]
  anchor?: number
  tintColor?: unknown
  userInterfaceStyle?: string
}
type Result =
  | { event: 'selected'; index: number }
  | { event: 'shared'; completed: boolean; activityType: string | null }
  | { event: 'dismissed' }
  | { event: 'error'; message: string }
let sequence = 0
const requests = new Map<number, (result: Result) => void>()

declare global {
  var peachPresentationResult: (request: number, json: string) => void
}
globalThis.peachPresentationResult = (request, json) => {
  const callback = requests.get(request)
  requests.delete(request)
  callback?.(JSON.parse(json))
}

function present(
  op: string,
  options: ShareOptions | ActionSheetOptions,
  complete: (result: Result) => void,
) {
  const request = ++sequence
  requests.set(request, complete)
  try {
    __peachCall(op, request, JSON.stringify(options))
  } catch (error) {
    requests.delete(request)
    throw error
  }
}

export function presentShare(options: ShareOptions) {
  return new Promise<{ completed: boolean; activityType: string | null }>(
    (resolve, reject) => {
      present('presentShare', options, (result) => {
        if (result.event === 'error') reject(new Error(result.message))
        else if (result.event === 'shared') resolve(result)
      })
    },
  )
}

export function presentActionSheet(
  options: ActionSheetOptions,
  selected: (index: number) => void,
) {
  present('presentActionSheet', options, (result) => {
    if (result.event === 'selected') selected(result.index)
  })
}

export function dismissActionSheet() {
  __peachCall('dismissActionSheet')
}
