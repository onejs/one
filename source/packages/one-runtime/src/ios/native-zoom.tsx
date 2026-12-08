import {
  createContext,
  forwardRef,
  useContext,
  useLayoutEffect,
  useRef,
  type ReactElement,
} from 'react'
import { NativeView } from '../native/view'
import { style } from '../web/client'
import { Box, observeHostChildren, type PeachInstance } from '../web/react-client'
import { sendNativeContainer } from './container-events'
import { ContainerKind, ContainerRecord } from './container-record'
import { NativeContainer } from './native-container'
import type {
  ZoomTransitionEnablerProps,
  ZoomTransitionSourceProps,
} from '../../../one-v3/src/platform/zoom/types'
import type { ViewProps } from '../../../one-v3/src/style/nativeStyleTypes'

export type ZoomSpec = Partial<ZoomTransitionEnablerProps> & {
  sourceBarButtonItemIdentifier?: string
}
export type ZoomRegistration = {
  register(key: string, spec: ZoomSpec): () => void
}
export const NativeZoomContext = createContext<
  (ZoomRegistration & { key: string }) | null
>(null)

export const NativeZoomEnabler = forwardRef<
  PeachInstance,
  ViewProps & ZoomTransitionEnablerProps
>(function NativeZoomEnabler(
  { zoomTransitionSourceIdentifier, dismissalBoundsRect, ...props },
  ref,
) {
  const stack = useContext(NativeZoomContext)
  if (!stack) throw new Error('zoom transition requires a native stack route')
  const { register, key } = stack
  const hasBounds = dismissalBoundsRect !== undefined
  const { minX, maxX, minY, maxY } = dismissalBoundsRect ?? {}
  useLayoutEffect(
    () =>
      register(key, {
        zoomTransitionSourceIdentifier,
        dismissalBoundsRect: hasBounds ? { minX, maxX, minY, maxY } : undefined,
      }),
    [register, key, zoomTransitionSourceIdentifier, hasBounds, minX, maxX, minY, maxY],
  )
  return <NativeView {...props} ref={ref} />
})

function zoomMarker(kind: 'zoomSource' | 'zoomAlignment') {
  return forwardRef<PeachInstance, ViewProps & ZoomTransitionSourceProps>(
    function ZoomMarker(
      { identifier, alignment, animateAspectRatioChange, ...props },
      ref,
    ) {
      const controller = useRef<{ send(spec: ContainerRecord): void }>(null)
      const hasAlignment = alignment !== undefined
      const { x = 0, y = 0, width = 0, height = 0 } = alignment ?? {}
      // zoom_record.h
      useLayoutEffect(() => {
        const out = new ContainerRecord(ContainerKind.zoomMarker)
          .string(identifier)
          .flag(hasAlignment)
        if (hasAlignment) out.number(x).number(y).number(width).number(height)
        controller.current!.send(out.flag(animateAspectRatioChange).flag(false))
      }, [identifier, hasAlignment, x, y, width, height, animateAspectRatioChange])
      return (
        <NativeContainer
          {...props}
          ref={ref}
          kind={kind}
          controller={controller}
          onEvent={() => {}}
        />
      )
    },
  )
}

export const NativeZoomSource = zoomMarker('zoomSource')

const contents = [style.ordinal('display', 'contents')]
const zoomRecord = (identifier: string, target: number) =>
  new ContainerRecord(ContainerKind.zoomMarker)
    .string(identifier)
    .flag(false)
    .flag(false)
    .flag(true)
    .number(target)
    .bytes()

// a zoom source with no view of its own: uikit finds its one child's view by id
export function NativeZoomSourceInteraction({
  identifier,
  children,
}: {
  identifier: string
  children: ReactElement
}) {
  const scope = useRef<PeachInstance>(null)
  useLayoutEffect(() => {
    const instance = scope.current!
    const owner = instance.node
    let target: number | undefined
    const sync = () => {
      const child = instance.firstChild
      const next = child && child.nodeType !== 3 ? child.node : undefined
      if (next === target) return
      if (target !== undefined)
        sendNativeContainer(owner, 'zoomSourceInteraction', zoomRecord('', target))
      target = next
      if (target !== undefined)
        sendNativeContainer(
          owner,
          'zoomSourceInteraction',
          zoomRecord(identifier, target),
        )
    }
    sync()
    const unsubscribe = observeHostChildren(instance, sync)
    return () => {
      unsubscribe()
      if (target !== undefined)
        sendNativeContainer(owner, 'zoomSourceInteraction', zoomRecord('', target))
    }
  }, [identifier])
  return (
    <Box ref={scope} style={contents}>
      {children}
    </Box>
  )
}
export const NativeZoomAlignment = zoomMarker('zoomAlignment')
