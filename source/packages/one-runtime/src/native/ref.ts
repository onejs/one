import { tagForInstance } from './tags'
import { measureCoreNodeRelativeTo } from './ui-node'
import type { PeachInstance } from '../web/react-client'
import type { NativeMeasurement } from './hostCallContract'
import type { ViewHandle } from './view-handle'

type Host = PeachInstance &
  Pick<ViewHandle, 'measure' | 'measureInWindow' | 'measureLayout'>
type Geometry = NativeMeasurement
const refs = new WeakMap<PeachInstance, Host>()

export function nativeRef(instance: PeachInstance): Host {
  const previous = refs.get(instance)
  if (previous) return previous
  const host = Object.assign(instance, {
    measure(callback: Parameters<Host['measure']>[0]) {
      __peachCall('measure', instance.node, (frame: Geometry) => {
        if (frame)
          callback(frame.x, frame.y, frame.width, frame.height, frame.pageX, frame.pageY)
      })
    },
    measureInWindow(callback: Parameters<Host['measureInWindow']>[0]) {
      __peachCall('measure', instance.node, (frame: Geometry) => {
        if (frame) callback(frame.pageX, frame.pageY, frame.width, frame.height)
      })
    },
    measureLayout(...[relative, success, failure]: Parameters<Host['measureLayout']>) {
      const frame = measureCoreNodeRelativeTo(instance, relative)
      if (frame) success(frame.x, frame.y, frame.width, frame.height)
      else failure?.()
    },
  })
  Object.defineProperty(host, '_nativeTag', { get: () => tagForInstance(instance) })
  refs.set(instance, host)
  return host
}
