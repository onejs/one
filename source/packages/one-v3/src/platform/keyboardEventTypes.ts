const keyboardNames = [
  'keyboardWillShow',
  'keyboardDidShow',
  'keyboardWillHide',
  'keyboardDidHide',
  'keyboardWillChangeFrame',
  'keyboardDidChangeFrame',
] as const
const keyboardCurves = ['keyboard', 'easeIn', 'easeOut', 'linear'] as const

type Coordinates = { screenX: number; screenY: number; width: number; height: number }
type KeyboardRecord = {
  name: (typeof keyboardNames)[number]
  startCoordinates: Coordinates
  endCoordinates: Coordinates
  duration: number
  easing: (typeof keyboardCurves)[number]
  isEventFromThisApp: boolean
}

export type KeyboardEventName = KeyboardRecord['name']
export type KeyboardEvent = Omit<KeyboardRecord, 'name'>
export type KeyboardEventListener = (event: KeyboardEvent) => void
