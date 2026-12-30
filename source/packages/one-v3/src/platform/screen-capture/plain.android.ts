import { instanceForTag } from '@one/runtime/native/tags'
import { callAndroidService } from '../androidService'
import { listenToDeviceService } from '../deviceService'
import { oneError } from '../errors'
import { createScreenCapture, type ScreenCaptureDriver } from './nativeScreenCapture'
import type { ScreenCaptureState } from './contracts'

export type { ScreenCaptureResult, ScreenCaptureState } from './contracts'

function call<Result>(method: string, options?: object): Promise<Result> {
  return callAndroidService('ScreenCapture', method, options)
}

function source<Event>(channel: string, valid: (event: unknown) => event is Event) {
  let subscriptions = 0
  return (listener: (event: Event) => void) => {
    const stop = listenToDeviceService(`ScreenCapture/${channel}`, valid, listener)
    if (++subscriptions === 1) void call('listen', { channel })
    let active = true
    return () => {
      if (!active) return
      active = false
      stop()
      if (--subscriptions === 0) void call('unlisten', { channel })
    }
  }
}

const driver: ScreenCaptureDriver = {
  getState: () => call('getState'),
  captureWindow: () => call('captureWindow'),
  captureView(tag) {
    const node = instanceForTag(tag)?.node
    if (node === undefined)
      return Promise.reject(
        oneError(
          'E_SCREEN_CAPTURE_VIEW',
          'ScreenCapture.captureView: view is not mounted',
        ),
      )
    return call('captureView', { node })
  },
  addStateListener: source(
    'state',
    (value): value is ScreenCaptureState =>
      value === 'active' || value === 'inactive' || value === 'unspecified',
  ),
  addScreenshotListener: source(
    'screenshot',
    (value): value is number => typeof value === 'number',
  ),
  prevent: () => call('prevent'),
  allow: () => call('allow'),
  isPrevented: () => call('isPrevented'),
}

export const { ScreenCapture, usePreventScreenCapture } = createScreenCapture(
  () => driver,
)
