export interface GestureSharedValue<T> {
  value: T
  addListener(id: number, listener: (value: T) => void): void
  removeListener(id: number): void
}
export function isGestureSharedValue<T>(
  value: T | GestureSharedValue<T>,
): value is GestureSharedValue<T> {
  return (
    typeof value === 'object' &&
    value !== null &&
    'value' in value &&
    'addListener' in value
  )
}
export function maybeUnpackValue<T>(value: T | GestureSharedValue<T>): T {
  return isGestureSharedValue(value) ? value.value : value
}
