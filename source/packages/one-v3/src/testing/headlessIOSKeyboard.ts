import { wasmRuntime } from '@one/runtime/core/web/wasm-runtime'
import { dispatchKeyboardEvent } from '@one/runtime/ios/keyboard-events'
import type { HeadlessMount } from './headlessRuntime'
import type { PeachDevice } from '@one/runtime/web/coreContract'

export function headlessIOSKeyboard(
  { core, surface, root, onClose }: HeadlessMount,
  device: PeachDevice,
) {
  const abi = wasmRuntime(core)

  const height = Math.min(301, device.height)
  let visible = false
  let overlays = false
  let active = true
  const hidden = { screenX: 0, screenY: device.height, width: device.width, height: 0 }
  const shown = { ...hidden, screenY: device.height - height, height }

  function update(next: boolean) {
    if (visible === next) return
    const event = {
      startCoordinates: visible ? shown : hidden,
      endCoordinates: next ? shown : hidden,
      duration: 0,
      easing: 'keyboard' as const,
      isEventFromThisApp: true,
    }
    dispatchKeyboardEvent(next ? 'keyboardWillShow' : 'keyboardWillHide', event)
    dispatchKeyboardEvent('keyboardWillChangeFrame', event)
    visible = next
    const view = abi.view()
    const { screenX, screenY, width, height } = event.endCoordinates
    for (const [index, value] of [screenX, screenY, width, height].entries()) {
      view.setFloat64(abi.scratch + index * 8, value, true)
    }
    abi.ok('peach_keyboard_update', abi.core, abi.scratch, next ? 1 : 0)
    const frame = next ? [screenX, screenY, width, height] : [0, 0, 0, 0]
    if (overlays)
      globalThis.peachVirtualKeyboardGeometry?.(frame[0], frame[1], frame[2], frame[3])
    dispatchKeyboardEvent(next ? 'keyboardDidShow' : 'keyboardDidHide', event)
    dispatchKeyboardEvent('keyboardDidChangeFrame', event)
  }

  function show() {
    if (!active) return
    const tag = root.activeElement?.dom?.tag
    update(tag === 'input' || tag === 'textarea')
  }

  const unsubscribe = root.subscribeFocus(() => queueMicrotask(show))
  onClose(() => {
    active = false
    unsubscribe()
  })
  return {
    show,
    frame() {
      return visible
        ? { x: shown.screenX, y: shown.screenY, width: shown.width, height: shown.height }
        : null
    },
    hide() {
      root.activeElement?.blur()
      update(false)
    },
    overlay(value: boolean) {
      overlays = value
      abi.call('peach_css_keyboard_overlays_content', abi.core, surface, Number(value))
      return visible
        ? [shown.screenX, shown.screenY, shown.width, shown.height]
        : [0, 0, 0, 0]
    },
  }
}
