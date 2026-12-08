import {
  ContainerKind,
  ContainerRecord,
  sameRecord,
} from '@one/runtime/ios/container-record'
import { nativeRef } from '@one/runtime/native/ref'
import { NativeView } from '@one/runtime/native/view'
import {
  forwardRef,
  useImperativeHandle,
  useLayoutEffect,
  useRef,
  type ComponentProps,
} from 'react'
import type UpstreamBlur from '../../../one-v3/src/platform/specs/OneNativeBlurNativeComponent.native'
import type UpstreamEdgeFade from '../../../one-v3/src/platform/specs/OneNativeEdgeFadeNativeComponent.native'
import type UpstreamMask from '../../../one-v3/src/platform/specs/OneNativeMaskNativeComponent.native'
import type { ViewProps } from '@one/runtime/react-native/View'
import type { PeachInstance } from '@one/runtime/web/react-client'

const NativeEffect = forwardRef<
  unknown,
  ViewProps & { kind: 'mask' | 'blur' | 'edgeFade'; write(record: ContainerRecord): void }
>(function NativeEffect({ kind, write, ...props }, ref) {
  const instance = useRef<PeachInstance>(null)
  const sent = useRef<Uint8Array>(new Uint8Array())
  useImperativeHandle(ref, () => nativeRef(instance.current!))
  useLayoutEffect(() => {
    // effect_record.h; a mask names its mask child, so a new child configures the host again
    const record = new ContainerRecord(
      kind === 'mask'
        ? ContainerKind.mask
        : kind === 'blur'
          ? ContainerKind.blur
          : ContainerKind.edgeFade,
    )
    const mask = kind === 'mask' ? instance.current!.children[0] : undefined
    if (mask) record.string(String(mask.node))
    else write(record)
    const bytes = record.bytes()
    if (sameRecord(sent.current, bytes)) return
    sent.current = bytes
    __peachCall('container', instance.current!.node, kind, bytes)
  })
  return <NativeView {...props} ref={instance} />
})

export const NativeMask = forwardRef<unknown, ComponentProps<typeof UpstreamMask>>(
  function NativeMask(props, ref) {
    return <NativeEffect {...props} ref={ref} kind="mask" write={() => {}} />
  },
)

export const NativeBlur = forwardRef<unknown, ComponentProps<typeof UpstreamBlur>>(
  function NativeBlur({ tint = 'default', intensity = 0.5, ...props }, ref) {
    return (
      <NativeEffect
        {...props}
        ref={ref}
        kind="blur"
        write={(record: ContainerRecord) => record.string(tint).number(intensity)}
      />
    )
  },
)

export const NativeEdgeFade = forwardRef<
  unknown,
  ComponentProps<typeof UpstreamEdgeFade>
>(function NativeEdgeFade(
  {
    fadeTop,
    fadeBottom,
    fadeLeft,
    fadeRight,
    curveTop,
    curveBottom,
    curveLeft,
    curveRight,
    fadeRadius,
    overlay,
    colorTop,
    colorBottom,
    colorLeft,
    colorRight,
    ...props
  },
  ref,
) {
  const write = (record: ContainerRecord) => {
    for (const fade of [fadeTop, fadeBottom, fadeLeft, fadeRight])
      record.optionalNumber(fade)
    for (const curve of [curveTop, curveBottom, curveLeft, curveRight])
      record.string(curve)
    record.optionalNumber(fadeRadius)
    record.flag(overlay)
    for (const color of [colorTop, colorBottom, colorLeft, colorRight])
      record.color(color)
  }
  return <NativeEffect {...props} ref={ref} kind="edgeFade" write={write} />
})
