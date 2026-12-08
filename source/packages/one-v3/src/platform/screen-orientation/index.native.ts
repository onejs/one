import { rethrowNativeError } from '../nativeError'
import { createNativeService } from '../serviceDriver.native'
import { validateCallback } from '../validateCallback'
import type { OneScreenOrientation } from '../specs/OneScreenOrientation.nitro'
import type { ScreenOrientationLock, ScreenOrientationValue } from './contracts'

export type { ScreenOrientationLock, ScreenOrientationValue } from './contracts'

let hybrid: OneScreenOrientation | undefined

function native(): OneScreenOrientation {
  hybrid ??= createNativeService<OneScreenOrientation>('OneScreenOrientation')
  return hybrid
}

function getOrientation(): Promise<ScreenOrientationValue> {
  return native().getOrientation().catch(rethrowNativeError)
}

function lock(orientation: ScreenOrientationLock): Promise<ScreenOrientationValue> {
  return native().lock(orientation).catch(rethrowNativeError)
}

function unlock(): Promise<ScreenOrientationValue> {
  return native().unlock().catch(rethrowNativeError)
}

function addChangeListener(
  onChange: (orientation: ScreenOrientationValue) => void,
): () => void {
  validateCallback(onChange, 'ScreenOrientation.addChangeListener requires a function')
  return native().addChangeListener(onChange)
}

export const ScreenOrientation = Object.freeze({
  getOrientation,
  lock,
  unlock,
  addChangeListener,
})
