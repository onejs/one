import { dispatchNativeCommand } from '@one/runtime/native/commands'
import {
  findCoreNodeAtPoint,
  getCoreUINode,
  measureCoreNode,
  measureCoreNodeRelativeTo,
} from '@one/runtime/native/ui-node'
import { sendAccessibilityEvent } from '@one/runtime/react-native/native-renderer'
import { createUIManager } from './shared/ui-manager'
import type { NativeViewManagerConfig } from './shared/ui-manager'

const implementations = new Proxy(
  {},
  {
    has: (_target, name) => {
      if (typeof name !== 'string') return false
      const registry: typeof import('./native-component-registry') = require('./native-component-registry')
      return registry.has(name)
    },
  },
)

export const UIManager = createUIManager({
  getNodeByHandle: getCoreUINode,
  measureNodeHandle: measureCoreNode,
  measureNodeHandleRelativeTo: measureCoreNodeRelativeTo,
  measureNativeNode(target, callback) {
    const frame = measureCoreNode(target)
    if (!frame) return callback()
    callback(frame.x, frame.y, frame.width, frame.height, frame.pageX, frame.pageY)
  },
  measureNativeNodeInWindow(target, callback) {
    const frame = measureCoreNode(target)
    if (!frame) return callback()
    callback(frame.pageX, frame.pageY, frame.width, frame.height)
  },
  dispatchViewManagerCommand(target, command, args = []) {
    const node = getCoreUINode(target)
    return (
      node !== null &&
      typeof command === 'string' &&
      dispatchNativeCommand(node.instance.node, command, args)
    )
  },
  nativeViewManagerConfigs: (): Record<string, NativeViewManagerConfig> =>
    process.env.VXRN_PLATFORM === 'android'
      ? { MenuView: { Commands: { show: 'show' } } }
      : {},
  nativeComponentImpls: () => implementations,
  nativeComponentAliases: {},
  configureNextLayoutAnimation() {
    throw new Error('layout animation has no core host')
  },
  findNodeAtPoint: findCoreNodeAtPoint,
  sendAccessibilityEvent(target, event) {
    sendAccessibilityEvent(target, event)
  },
})

export default UIManager
