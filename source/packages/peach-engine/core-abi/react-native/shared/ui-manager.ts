import type { LayoutAnimationConfig } from '../../../src/react-native/layout-animation'

export type NativeViewManagerConfig = {
  Commands?: Record<string, string | number>
  Constants?: Record<string, unknown>
  NativeProps?: Record<string, unknown>
  directEventTypes?: Record<string, unknown>
  bubblingEventTypes?: Record<string, unknown>
}

type HostNode<T> = {
  parent: T | null
  id: number
  focus(): void
  blur(): void
}
type Rect = {
  x: number
  y: number
  width: number
  height: number
  pageX: number
  pageY: number
}
type EventName = 'click' | 'focus' | 'viewHoverEnter' | 'windowStateChange'
const AccessibilityEventTypes = {
  typeViewClicked: 1,
  typeViewFocused: 8,
  typeWindowStateChanged: 32,
}

export function createUIManager<T extends HostNode<T>>(host: {
  isAndroid: () => boolean
  measureNativeNode: (
    target: unknown,
    cb: (
      x?: number,
      y?: number,
      width?: number,
      height?: number,
      pageX?: number,
      pageY?: number,
    ) => void,
  ) => void
  measureNativeNodeInWindow: (
    target: unknown,
    cb: (x?: number, y?: number, width?: number, height?: number) => void,
  ) => void
  measureNodeHandleRelativeTo: (
    target: unknown,
    relative: unknown,
  ) => Omit<Rect, 'pageX' | 'pageY'> | null
  measureNodeHandle: (target: unknown) => Rect | null
  getNodeByHandle: (target: unknown) => T | null
  dispatchViewManagerCommand: (
    target: unknown,
    command: string | number,
    args?: unknown[],
  ) => boolean
  nativeViewManagerConfigs: () => Record<string, NativeViewManagerConfig | null>
  nativeComponentImpls: () => Record<string, unknown>
  nativeComponentAliases: Record<string, string>
  configureNextLayoutAnimation: (
    config: LayoutAnimationConfig,
    onComplete?: () => void,
    onError?: () => void,
  ) => void
  findNodeAtPoint: (node: T, x: number, y: number) => T | null
  sendAccessibilityEvent: (target: unknown, event: EventName) => void
}) {
  const {
    isAndroid,
    measureNativeNode,
    measureNativeNodeInWindow,
    measureNodeHandleRelativeTo,
    measureNodeHandle,
    getNodeByHandle,
    dispatchViewManagerCommand,
    nativeViewManagerConfigs,
    nativeComponentImpls,
    nativeComponentAliases,
    configureNextLayoutAnimation,
    findNodeAtPoint,
    sendAccessibilityEvent,
  } = host
  function raiseSoftError(methodName: string, details?: string): void {
    console.error(
      `[ReactNative Architecture][JS] '${methodName}' is not available in the new React Native architecture.` +
        (details ? ` ${details}` : ''),
    )
  }

  return {
    measure: measureNativeNode,
    measureInWindow: measureNativeNodeInWindow,
    measureLayout: (node: any, relativeNode: any, onFail: Function, cb: Function) => {
      const measured = measureNodeHandleRelativeTo(node, relativeNode)
      if (!measured) return onFail?.()
      cb(measured.x, measured.y, measured.width, measured.height)
    },
    measureLayoutRelativeToParent: (node: any, onFail: Function, cb: Function) => {
      const resolved = measureNodeHandle(node)
      if (!resolved) return onFail?.()
      cb(resolved.x, resolved.y, resolved.width, resolved.height)
    },
    viewIsDescendantOf: (
      reactTag: any,
      ancestorReactTag: any,
      callback: (result: [boolean]) => void,
    ) => {
      const node = getNodeByHandle(reactTag)
      if (!node) {
        console.error(
          `viewIsDescendantOf() noop: Cannot find view with reactTag ${reactTag}`,
        )
        return
      }
      const ancestor = getNodeByHandle(ancestorReactTag)
      if (!ancestor) {
        console.error(
          `viewIsDescendantOf() noop: Cannot find view with ancestorReactTag ${ancestorReactTag}`,
        )
        return
      }
      let isAncestor = false
      for (let cur = node.parent; cur; cur = cur.parent) {
        if (cur === ancestor) {
          isAncestor = true
          break
        }
      }
      callback([isAncestor])
    },
    dispatchViewManagerCommand,
    setJSResponder: () => {},
    clearJSResponder: () => {},
    getViewManagerConfig: (name: string) =>
      nativeViewManagerConfigs()[name] ?? {
        Commands: {},
        Constants: {},
        NativeProps: {},
        bubblingEventTypes: {},
        directEventTypes: {},
      },
    hasViewManagerConfig: (name: string) =>
      name in nativeComponentImpls() ||
      name in nativeComponentAliases ||
      nativeViewManagerConfigs()[name] != null,
    createView: (..._args: unknown[]) => raiseSoftError('createView'),
    updateView: (..._args: unknown[]) => raiseSoftError('updateView'),
    setChildren: (..._args: unknown[]) => raiseSoftError('setChildren'),
    manageChildren: (..._args: unknown[]) => raiseSoftError('manageChildren'),
    lazilyLoadView: (..._args: unknown[]) => raiseSoftError('lazilyLoadView'),
    setLayoutAnimationEnabledExperimental: (_enabled: boolean) => {},
    getConstantsForViewManager: (name: string) =>
      nativeViewManagerConfigs()[name] ?? null,
    getDefaultEventTypes: (): string[] => [],
    configureNextLayoutAnimation: (
      config: any,
      onComplete?: () => void,
      onError?: () => void,
    ) => {
      configureNextLayoutAnimation(config, onComplete, onError)
    },
    focus: (reactTag: unknown) => {
      const node = getNodeByHandle(reactTag)
      if (!node) {
        console.error(`focus() noop: Cannot find view with tag #${String(reactTag)}`)
        return
      }
      node.focus()
    },
    blur: (reactTag: unknown) => {
      const node = getNodeByHandle(reactTag)
      if (!node) {
        console.error(`blur() noop: Cannot find view with tag #${String(reactTag)}`)
        return
      }
      node.blur()
    },
    findSubviewIn: (
      reactTag: unknown,
      point: [number, number],
      callback: (
        tag: number,
        left: number,
        top: number,
        width: number,
        height: number,
      ) => void,
    ) => {
      const node = getNodeByHandle(reactTag)
      if (!node) {
        console.error(
          `findSubviewIn() noop: Cannot find view with reactTag ${String(reactTag)}`,
        )
        return
      }
      const hit = findNodeAtPoint(node, point[0], point[1])
      if (!hit) {
        console.error('findSubviewIn(): Cannot find node at point')
        return
      }
      const measured = measureNodeHandle(hit)
      if (!measured) return
      callback(hit.id, measured.pageX, measured.pageY, measured.width, measured.height)
    },
    sendAccessibilityEvent: (reactTag: unknown, eventType: number) => {
      if (eventType === AccessibilityEventTypes.typeViewFocused)
        return sendAccessibilityEvent(reactTag, 'focus')
      if (eventType === AccessibilityEventTypes.typeWindowStateChanged)
        return sendAccessibilityEvent(reactTag, 'windowStateChange')
      if (eventType === AccessibilityEventTypes.typeViewClicked)
        return sendAccessibilityEvent(reactTag, 'click')
      if (eventType === 128) return sendAccessibilityEvent(reactTag, 'viewHoverEnter')
      console.error(
        `sendAccessibilityEvent() dropping event: Called with unsupported eventType: ${eventType}`,
      )
    },
    getConstants: () => (isAndroid() ? { AccessibilityEventTypes } : {}),
  }
}
