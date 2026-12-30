import { useImperativeHandle, useLayoutEffect, useRef, useState, type Ref } from 'react'
import { WebView } from '../platform/WebView'
import { focusDOMInput, type WebViewHandle } from '../platform/webViewTypes'
import { DOMNativeBridge, serializeProps } from './nativeBridge'
import { DOM_PROTOCOL_VERSION } from './protocol'
import { DOMBridgeError, serializeError } from './serialize'
import type { DOMProps, DOMValue } from './types'

// a release embeds the built page; development loads it from the dev server
type DOMPage = { html: string } | { url: string }
type DOMDocument = { epoch: string; html: string; baseUrl?: string }
type Handle = Record<string, (...args: unknown[]) => Promise<DOMValue | void>>

// the browserBridge.ts transport, installed before the page's module. sends
// queue until the web view's bridge exists; android installs it after start.
function transport(bootstrap: string, development: boolean) {
  return `<script>(() => {
const bootstrap = ${bootstrap}
const listeners = new Set()
let queued = []
const flush = (bridge) => { for (const raw of queued) bridge.postMessage(raw); queued = undefined }
if (window.oneWebView) queued = undefined
else Object.defineProperty(window, 'oneWebView', { configurable: true, set(bridge) {
  Object.defineProperty(window, 'oneWebView', { value: bridge, writable: true, configurable: true })
  flush(bridge)
} })
const send = (raw) => queued ? queued.push(raw) : window.oneWebView.postMessage(raw)
// android can keep the same activeElement while another native view owns focus.
if (${process.env.ONE_PLATFORM === 'android'}) {
  const focus = HTMLElement.prototype.focus
  HTMLElement.prototype.focus = function(...args) {
    focus.apply(this, args)
    if (listeners.size && this.matches(':read-write') && this.getRootNode().activeElement === this && !document.hasFocus())
      send(JSON.stringify({ version: ${DOM_PROTOCOL_VERSION}, epoch: bootstrap.epoch, type: 'focus' }))
  }
}
// a module that throws while evaluating still reaches the host
const early = (error, fallback) => {
  let failure = { name: 'Error', message: fallback }
  if (error instanceof Error) {
    failure = { name: String(error.name || 'Error'), message: String(error.message) }
    if (typeof error.code === 'string') failure.code = error.code
    if (${development} && typeof error.stack === 'string') failure.stack = error.stack
  } else if (error !== undefined) failure.message = String(error)
  send(JSON.stringify({ version: ${DOM_PROTOCOL_VERSION}, epoch: bootstrap.epoch, type: 'error', error: failure }))
}
const onError = (event) => {
  if (event instanceof ErrorEvent) early(event.error, event.message || 'Script error')
  else if (event.target instanceof HTMLScriptElement || event.target instanceof HTMLLinkElement)
    early(undefined, 'Failed to load ' + (event.target.src || event.target.href))
}
const onRejection = (event) => early(event.reason, 'Unhandled promise rejection')
addEventListener('error', onError, true)
addEventListener('unhandledrejection', onRejection)
Object.defineProperty(globalThis, '__oneDOMReceive', {
  value: (raw) => { for (const listener of [...listeners]) listener(raw) },
})
Object.defineProperty(globalThis, '__oneDOM', { value: Object.freeze({
  bootstrap,
  postMessage(raw) {
    if (typeof raw !== 'string') throw new TypeError('One DOM messages are strings')
    send(raw)
  },
  subscribe(listener) {
    removeEventListener('error', onError, true)
    removeEventListener('unhandledrejection', onRejection)
    listeners.add(listener)
    return () => { listeners.delete(listener) }
  },
}) })
})()</script>`
}

function documentHTML(page: string, bootstrap: object, scrollEnabled: boolean) {
  const head =
    transport(JSON.stringify(bootstrap).replaceAll('<', '\\u003c'), __DEV__) +
    (scrollEnabled ? '' : '<style>html,body{overflow:hidden}</style>')
  const doctype = /^<!doctype html>/i.exec(page)?.[0] ?? ''
  return doctype + head + page.slice(doctype.length)
}

function reportDOMError(
  entryId: string,
  epoch: string | undefined,
  dom: DOMProps | undefined,
  error: unknown,
) {
  const detail = { entryId, epoch, ...serializeError(error, __DEV__) }
  if (dom?.onError) dom.onError(detail)
  else console.error('[one/dom]', detail)
}

/** the native transform replaces a 'use dom' module's default export with this host. */
export function createDOMComponent(entryId: string, page: DOMPage) {
  function DOMComponent({
    dom,
    ref,
    ...props
  }: Record<string, unknown> & { dom?: DOMProps; ref?: Ref<Handle | null> }) {
    const web = useRef<WebViewHandle & { [focusDOMInput]?(): void }>(null)
    const options = useRef(dom)
    const bridge = useRef<DOMNativeBridge>(null)
    const [current, setCurrent] = useState<DOMDocument>()
    const [handle, setHandle] = useState<Handle | null>(null)
    const [height, setHeight] = useState<number>()
    const serialized = serializeProps(props)
    const scrollEnabled = dom?.scrollEnabled ?? true
    const report = (error: unknown) =>
      reportDOMError(entryId, bridge.current?.epoch, options.current, error)
    useLayoutEffect(() => {
      options.current = dom
      if (!bridge.current) {
        const created: DOMNativeBridge = new DOMNativeBridge(
          serialized,
          (raw) => {
            if (!web.current)
              throw new DOMBridgeError('One DOM host is unmounted', 'DOM_DISPOSED')
            web.current.evaluate(`globalThis.__oneDOMReceive?.(${JSON.stringify(raw)})`)
          },
          (message) => {
            if (message.type === 'document') {
              setHandle(null)
              setHeight(undefined)
            } else if (message.type === 'handle') {
              setHandle(
                message.methods.length ? created.createHandle(message.methods) : null,
              )
            } else if (message.type === 'size') {
              setHeight(message.height)
            } else if (message.type === 'focus') {
              web.current?.[focusDOMInput]?.()
            } else if (message.type === 'error') {
              reportDOMError(
                entryId,
                created.epoch,
                options.current,
                Object.assign(new Error(message.error.message), message.error),
              )
            }
          },
          (error) => reportDOMError(entryId, created.epoch, options.current, error),
          __DEV__,
        )
        bridge.current = created
      }
      bridge.current.commit(bridge.current.prepare(serialized))
    })
    useLayoutEffect(() => {
      const target = bridge.current!
      let live = true
      const start = (html: string, baseUrl?: string) => {
        if (!live) return
        const epoch = crypto.randomUUID()
        target.startDocument(epoch)
        const bootstrap = {
          version: DOM_PROTOCOL_VERSION,
          entryId,
          epoch,
          ...target.state,
        }
        setCurrent({ epoch, html: documentHTML(html, bootstrap, scrollEnabled), baseUrl })
      }
      if ('html' in page) start(page.html)
      else
        fetch(page.url)
          .then((response) => {
            if (!response.ok)
              throw new DOMBridgeError(
                `One DOM page responded ${response.status}`,
                'DOM_LOAD_FAILED',
              )
            return response.text()
          })
          .then(
            (html) => start(html, page.url),
            (error) => reportDOMError(entryId, target.epoch, options.current, error),
          )
      return () => {
        live = false
        target.dispose()
      }
    }, [scrollEnabled])
    useImperativeHandle<Handle | null, Handle | null>(ref, () => handle, [handle])
    const fail = (error: DOMBridgeError) => {
      bridge.current?.dispose()
      report(error)
    }
    if (!current) return null
    return (
      <WebView
        key={current.epoch}
        ref={web}
        source={{ html: current.html, baseUrl: current.baseUrl }}
        // a DOM component lays out like a block, filling its container's width
        style={{
          width: '100%',
          ...dom?.style,
          ...(dom?.matchContents && height !== undefined ? { height } : undefined),
        }}
        onMessage={(raw) => {
          try {
            bridge.current?.receive(raw)
          } catch (error) {
            report(error)
          }
        }}
        onLoadEnd={() => options.current?.onLoad?.({ entryId, epoch: current.epoch })}
        onError={(message) => fail(new DOMBridgeError(message, 'DOM_LOAD_FAILED'))}
        onHttpError={(status) =>
          fail(new DOMBridgeError(`One DOM page responded ${status}`, 'DOM_LOAD_FAILED'))
        }
        onProcessTerminate={() =>
          fail(
            new DOMBridgeError(
              'One DOM browser process terminated',
              'DOM_PROCESS_TERMINATED',
            ),
          )
        }
      />
    )
  }
  DOMComponent.displayName = `OneDOM(${entryId})`
  return DOMComponent
}
