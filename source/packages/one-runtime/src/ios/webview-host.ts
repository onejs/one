import { useCallback, useLayoutEffect, useRef } from 'react'
import type { PeachInstance } from '../web/react-client'

type Listener = (event: string, payload: Record<string, unknown>) => void
const handlers = new Map<number, Listener>()

declare global {
  var peachWebViewEvent: (node: string, event: string, payload: string) => void
}

globalThis.peachWebViewEvent = (node, event, payload) =>
  handlers.get(Number(node))?.(event, JSON.parse(payload))

export function useWebViewHost(
  ref: { current: PeachInstance | null },
  specification: object,
  listener: Listener,
  afterFirstFrame = false,
) {
  const latest = useRef(listener)
  const configured = useRef(false)
  const pending = useRef<string | null>(null)
  const configure = useCallback(() => {
    const json = pending.current
    if (json === null) return
    pending.current = null
    configured.current = true
    __peachCall('webView', ref.current!.node, json)
  }, [ref])

  useLayoutEffect(() => {
    latest.current = listener
  })
  useLayoutEffect(() => {
    const node = ref.current!.node
    handlers.set(node, (event, payload) => latest.current(event, payload))
    return () => {
      handlers.delete(node)
      pending.current = null
      if (configured.current) {
        configured.current = false
        __peachCall('webViewRelease', node)
      }
    }
  }, [ref])
  const json = JSON.stringify(specification)
  useLayoutEffect(() => {
    pending.current = json
    if (!afterFirstFrame || configured.current) configure()
  }, [json, afterFirstFrame, configure])
  useLayoutEffect(() => {
    if (!afterFirstFrame) return
    // the host mounts after animation callbacks, so the second callback follows its first commit.
    let frame = requestAnimationFrame(() => {
      frame = requestAnimationFrame(configure)
    })
    return () => cancelAnimationFrame(frame)
  }, [afterFirstFrame, configure])
  return configure
}
