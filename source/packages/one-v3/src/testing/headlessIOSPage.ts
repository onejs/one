import { wasmRuntime } from '@one/runtime/core/web/wasm-runtime'
import { withNativeStylesheets } from '@one/runtime/one/native-stylesheets'
import {
  NodeKind,
  Personality,
  ScrollFlag,
  type PeachDevice,
} from '@one/runtime/web/coreContract'
import { packCssColor } from '@one/runtime/web/pack-ops'
import { runtimeScheduler } from '../react-runtime/scheduler'
import { headlessIOSKeyboard } from './headlessIOSKeyboard'
import { headlessIOSServices } from './headlessIOSServices'
import { headlessIOSSheets } from './headlessIOSSheets'
import { mountHeadless, type HeadlessHost } from './headlessRuntime'
import type { Work } from '../react-runtime/hostContract'
import type { NativeState, TestEvent } from './types'
import type {} from '@one/runtime/one/start-apple-root'
import type { ReactNode } from 'react'

export function registerHeadlessIOS(
  start: () => Promise<void>,
  scheme: string | undefined,
) {
  globalThis.oneHeadlessIOSMount = (host) => {
    const options = host.options
    const scheduler = runtimeScheduler(null, (flush) => {
      host.clock.globals.setTimeout(flush)
    })
    globalThis.nativeRuntimeScheduler = {
      unstable_NormalPriority: 3,
      unstable_scheduleCallback: (_priority: number, work: Work) => ({
        cancel: scheduler.schedule(work),
      }),
      unstable_cancelCallback: (task: { cancel(): void }) => task.cancel(),
      unstable_shouldYield: () => scheduler.shouldYield(true),
    }
    const device: PeachDevice = {
      width: options.width ?? 402,
      height: options.height ?? 874,
      dark: options.appearance === 'dark',
      scale: 3,
      personality: Personality.ios,
      safeLeft: 0,
      cornerRadii: [62, 62, 62, 62],
      safeRight: 0,
      safeTop: 62,
      safeBottom: 34,
    }
    const events: TestEvent[] = []
    const documents = new Map<number, AbortController>()
    let route = options.path ?? '/'
    let keyboardFrame: () => NativeState['keyboardFrame'] = () => null
    return mountHeadless(
      host,
      async (mount) => {
        const tree = Promise.withResolvers<ReactNode>()
        const keyboard = headlessIOSKeyboard(mount, device)
        keyboardFrame = keyboard.frame
        const placeSheet = headlessIOSSheets(mount, device)
        globalThis.peachDevice = device
        const viewport = {
          width: device.width,
          height: device.height,
          scale: device.scale,
        }
        const safeArea = {
          top: device.safeTop,
          bottom: device.safeBottom,
          left: device.safeLeft,
          right: device.safeRight,
        }
        Reflect.set(
          globalThis,
          'NitroModulesProxy',
          headlessIOSServices(host.storage, device, events),
        )
        globalThis.nativeModuleProxy = {
          KeyboardObserver: { addListener() {}, removeListeners() {} },
        }
        Reflect.set(
          globalThis,
          '__peachCall',
          (operation: string, ...args: unknown[]) => {
            switch (operation) {
              case 'deviceMetrics':
                return {
                  window: viewport,
                  screen: viewport,
                  safeArea,
                  safeAreaCornerRadius: 62,
                }
              case 'initialAppleURL': {
                const path = options.path ?? '/'
                return scheme ? scheme + '://' + path : path
              }
              case 'platformConstants':
                return {
                  interfaceIdiom: 'phone',
                  osVersion: '27.0',
                  systemName: 'iOS',
                  isTesting: true,
                }
              case 'appleAppState':
                return 'active'
              case 'assetScale':
                return device.scale
              case 'normalizeBarColor':
                return typeof args[0] === 'string'
                  ? packCssColor(wasmRuntime(mount.core), args[0])
                  : null
              case 'assetURL':
                if (typeof args[1] !== 'string')
                  throw new Error('The iOS test asset is missing')
                return 'data:application/octet-stream;base64,' + args[1]
              case 'bundleURL':
                return 'file:///app.js'
              case 'webViewRelease':
              case 'webView': {
                const [node, config] = args
                if (typeof node !== 'number') throw new Error('Invalid web view node')
                documents.get(node)?.abort()
                documents.delete(node)
                if (operation === 'webViewRelease') return
                if (typeof config !== 'string')
                  throw new Error('Invalid web view configuration')
                const { source } = JSON.parse(config)
                const inline = typeof source?.html === 'string'
                const url = inline ? (source.baseUrl ?? 'about:blank') : source?.uri
                if (typeof url !== 'string') throw new Error('Invalid web view source')
                const load = new AbortController()
                documents.set(node, load)
                const emit = (event: string, payload: object) => {
                  if (!load.signal.aborted)
                    globalThis.peachWebViewEvent(
                      String(node),
                      event,
                      JSON.stringify(payload),
                    )
                }
                const navigation = { url, canGoBack: false, canGoForward: false }
                // headless loads the document through the test's fetch stubs, without running page scripts.
                queueMicrotask(async () => {
                  if (load.signal.aborted) return
                  emit('onLoadingStart', navigation)
                  if (!inline) {
                    try {
                      const response = await fetch(url, { signal: load.signal })
                      if (!response.ok)
                        emit('onHttpError', { statusCode: response.status })
                      await response.arrayBuffer()
                    } catch (error) {
                      emit('onLoadingError', { description: String(error) })
                      return
                    }
                  }
                  emit('onLoadingFinish', navigation)
                })
                return
              }
              case 'safeAreaProvider': {
                const [node, insets, attachment] = args
                if (typeof node !== 'number')
                  throw new Error('Invalid safe-area host node')
                queueMicrotask(() => {
                  if (insets)
                    globalThis.peachSafeAreaChanged(String(node), {
                      insetTop: safeArea.top,
                      insetRight: safeArea.right,
                      insetBottom: safeArea.bottom,
                      insetLeft: safeArea.left,
                      frameX: 0,
                      frameY: 0,
                      frameWidth: viewport.width,
                      frameHeight: viewport.height,
                      cornerRadius: 62,
                    })
                  if (attachment)
                    globalThis.peachSafeAreaChanged(String(node), { attached: true })
                })
                return
              }
              case 'diagnosticsEnabled':
              case 'layerShader':
                return false
              case 'swiftUIControl':
                return typeof args[0] === 'string' && args[0].startsWith('OneNative')
                  ? { commands: [], props: [] }
                  : null
              // headless draws no pixels, and null is the api's answer for no picture
              case 'captureElement':
                return null
              case 'diagnosticsRoute': {
                const href = args[1]
                if (typeof href !== 'string')
                  throw new Error('Invalid headless iOS route')
                route = href
                events.push({ type: 'navigation', route })
                return
              }
              case 'devMenuEnabled':
              case 'setAppleAppearance':
              case 'markdownPrefetch':
              case 'imagePrefetch':
              case 'swiftView':
              case 'scrollInsetAdjustment':
              case 'flashScrollIndicators':
              case 'holdLaunchScreen':
              case 'hideLaunchScreen':
              case 'firstRouteRendered':
              case 'startupFailed':
                return
              case 'container': {
                const [node, kind, record] = args
                if (kind !== 'sheet') return
                if (typeof node !== 'number' || !(record instanceof Uint8Array))
                  throw new Error('Invalid headless iOS sheet')
                placeSheet(node, record)
                return
              }
              case 'virtualKeyboardOverlaysContent':
                return keyboard.overlay(Boolean(args[0]))
              case 'keyboardFocus':
                return keyboard.show()
              case 'keyboardDismiss':
                return keyboard.hide()
              case 'listItemFrame': {
                const [node, index] = args
                if (typeof node !== 'number' || typeof index !== 'number')
                  throw new Error('Invalid headless iOS list item request')
                return mount.core.listItemFrame(node, index)
              }
              case 'scrollListToIndex': {
                const [node, index, position, offset, animated, clampToContent] = args
                if (
                  typeof node !== 'number' ||
                  typeof index !== 'number' ||
                  typeof position !== 'number' ||
                  typeof offset !== 'number'
                )
                  throw new Error('Invalid headless iOS list scroll request')
                let scroll = mount.root.getNode(node)?.parentElement
                while (scroll && scroll.kind !== NodeKind.scroll)
                  scroll = scroll.parentElement
                if (!scroll) return
                const props = scroll.props.scroll
                const horizontal = Boolean((props?.flags ?? 0) & ScrollFlag.horizontal)
                const frame = mount.core.listItemFrame(node, index)
                const viewport = horizontal ? scroll.clientWidth : scroll.clientHeight
                const length = horizontal ? frame.width : frame.height
                let target =
                  (horizontal ? frame.x : frame.y) -
                  position * (viewport - length) -
                  offset
                if (clampToContent) {
                  const inset = props?.adjustedInset
                  const start = -(horizontal ? (inset?.left ?? 0) : (inset?.top ?? 0))
                  const content = horizontal ? scroll.scrollWidth : scroll.scrollHeight
                  const end =
                    content -
                    viewport +
                    (horizontal ? (inset?.right ?? 0) : (inset?.bottom ?? 0))
                  target = Math.max(start, Math.min(end, target))
                } else {
                  target = Math.max(0, target)
                }
                scroll.scrollTo({
                  left: horizontal ? target : 0,
                  top: horizontal ? 0 : target,
                  behavior: animated ? 'smooth' : 'instant',
                })
                return
              }
              case 'scrollTo':
              case 'scrollToEnd': {
                const [node, x, y, animated] = args
                if (
                  typeof node !== 'number' ||
                  typeof x !== 'number' ||
                  typeof y !== 'number'
                )
                  throw new Error('Invalid headless iOS scroll request')
                const view = mount.root.getNode(node)
                if (!view) return
                if (operation === 'scrollToEnd')
                  view.scrollTo(
                    y ? { left: view.scrollWidth } : { top: view.scrollHeight },
                  )
                else
                  view.scrollTo({
                    left: x,
                    top: y,
                    behavior: animated ? 'smooth' : 'instant',
                  })
                return
              }
              default:
                throw new Error(`Unsupported headless iOS host call: ${operation}`)
            }
          },
        )
        globalThis.peachStartTenantRoot = (prepare) => {
          prepare({ headless: true }).then(
            (app) => tree.resolve(withNativeStylesheets(app)),
            tree.reject,
          )
        }
        await start()
        return tree.promise
      },
      device,
      {
        snapshot: () => ({ route, keyboardFrame: keyboardFrame(), menu: null }),
        events: async () => [...events],
      },
    )
  }
}
