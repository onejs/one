import { containerListeners } from '@one/runtime/ios/container-events'
import {
  bindNumber,
  bindStyleValue,
  flushBindings,
  value,
} from '@one/runtime/value/client'
import type { HeadlessMount } from './headlessRuntime'
import type { PeachDevice, PeachNode } from '@one/runtime/web/coreContract'

// uikit sizes a sheet's content (PeachSheet.mm places it). here a presented sheet
// covers the page, and a closed one waits one width to the right, as on the device
export function headlessIOSSheets(
  { core, root, onClose }: HeadlessMount,
  { width, height }: PeachDevice,
) {
  const placed = new Map<
    PeachNode,
    { left: ReturnType<typeof value<number>>; top: ReturnType<typeof value<number>> }
  >()
  const shown = new Set<PeachNode>()
  onClose(() => {
    placed.clear()
    shown.clear()
  })

  return function place(sheet: PeachNode, record: Uint8Array) {
    const host = root.getNode(sheet)
    const content = host?.children[0]
    if (!host || !content) return
    let at = placed.get(content.node)
    if (!at) {
      at = { left: value(width), top: value(0) }
      placed.set(content.node, at)
      for (const binding of [
        bindNumber('left', at.left),
        bindNumber('top', at.top),
        bindNumber('width', value(width)),
        bindNumber('height', value(height)),
      ])
        bindStyleValue(core, content.node, binding)
    }
    // sheet_record.h: a kind and a field count, then isPresented, acknowledgedEvent and revision
    const fields = new DataView(record.buffer, record.byteOffset)
    const presented = fields.getFloat64(8, true)
    if (presented) shown.add(sheet)
    else if (shown.delete(sheet)) {
      const event = {
        event: 'dismiss',
        payload: { revision: fields.getFloat64(24, true) },
      }
      queueMicrotask(() => containerListeners.get(sheet)?.(event))
    }
    const origin = host.container.core.nodeBoundingClientRect(sheet)
    at.left.set(presented ? -origin.x : width)
    at.top.set(presented ? -origin.y : 0)
    flushBindings(core)
  }
}
