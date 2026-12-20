/// <reference path="./image-internals.d.ts" />

import { flattenStyleObject } from '@one/runtime/globals/flatten-style'
import {
  nativeAccessibility,
  accessibilityAction,
  type NativeAccessibilityProps,
} from '@one/runtime/native/accessibility'
import { nativeRef } from '@one/runtime/native/ref'
import { nativeLayoutEvent } from '@one/runtime/native/view-host'
import { Image, type PeachInstance } from '@one/runtime/web/react-client'
import { forwardRef, useImperativeHandle, useLayoutEffect, useRef, useState } from 'react'
import { convertObjectFitToResizeMode } from 'react-native/Libraries/Image/ImageUtils'
import resolveAssetSource from 'react-native/Libraries/Image/resolveAssetSource'
import type { StyleProp } from '../../../one-v3/src/style/nativeStyleTypes'
import type { ViewProps } from '@one/runtime/native/view-props'

type ImageStyle = {
  objectFit?: Parameters<typeof convertObjectFitToResizeMode>[0]
  resizeMode?: 'cover' | 'contain' | 'stretch' | 'center' | 'repeat' | 'none'
  tintColor?: string | number
}
type ImageSource = { uri?: string; width?: number; height?: number; scale?: number }
type ImageEvent<T> = { nativeEvent: T }

function imageSources(source: ImageViewProps['source']): readonly ImageSource[] {
  const resolved = resolveAssetSource(source)
  if (resolved == null) return []
  if (Array.isArray(resolved)) return resolved
  if (
    typeof resolved !== 'object' ||
    !('uri' in resolved) ||
    typeof resolved.uri !== 'string'
  )
    throw new Error('invalid image source')
  return [resolved]
}

// RCTImageView's props as Image.ios.js passes them
type ImageViewProps = NativeAccessibilityProps & {
  onLayout?: ViewProps['onLayout']
  source?: readonly ImageSource[] | ImageSource | number
  style?: StyleProp<ImageStyle>
  resizeMode?: ImageStyle['resizeMode']
  tintColor?: ImageStyle['tintColor']
  onLoadStart?(event: ImageEvent<object>): void
  onLoad?(
    event: ImageEvent<{ source: { uri: string; width: number; height: number } }>,
  ): void
  onLoadEnd?(event: ImageEvent<object>): void
  onError?(event: ImageEvent<{ error: string }>): void
}

const scale = () => peachDevice.scale
const nativeDecode = process.env.VXRN_PLATFORM === 'ios'
const imageListeners = new Map<
  number,
  (uri: string, width: number, height: number) => void
>()

declare global {
  var peachNativeImageDecoded: (
    node: string,
    uri: string,
    width: number,
    height: number,
  ) => void
}

if (nativeDecode) {
  globalThis.peachNativeImageDecoded = (node, uri, width, height) =>
    imageListeners.get(Number(node))?.(uri, width, height)
}

// ImageShadowNode::getImageSource: one source as is, else the source whose
// pixel area best fits the laid out box
function pick(sources: readonly ImageSource[], width: number, height: number) {
  if (sources.length <= 1) return sources[0]
  if (!width || !height) return undefined
  const target = width * height * scale() ** 2
  let best: ImageSource | undefined
  let bestFit = Number.POSITIVE_INFINITY
  for (const source of sources) {
    const sourceScale = source.scale || scale()
    const fit = Math.abs(
      1 - ((source.width ?? 0) * (source.height ?? 0) * sourceScale ** 2) / target,
    )
    if (fit < bestFit) {
      bestFit = fit
      best = source
    }
  }
  return best
}

// RCTImageComponentView's events: loadStart when the source changes, then
// load or error, each followed by loadEnd
export const NativeImage = forwardRef<unknown, ImageViewProps>(
  function NativeImage(props, forwarded) {
    const ref = useRef<PeachInstance>(null)
    useImperativeHandle(forwarded, () => nativeRef(ref.current!))
    const sources = imageSources(props.source)
    const [size, setSize] = useState({ width: 0, height: 0 })
    const uri = pick(sources, size.width, size.height)?.uri || undefined
    const imageStyle = flattenStyleObject<ImageStyle>(props.style)
    const resizeMode =
      convertObjectFitToResizeMode(imageStyle?.objectFit) ??
      props.resizeMode ??
      imageStyle?.resizeMode
    const handlers = useRef(props)
    useLayoutEffect(() => {
      handlers.current = props
    })
    const report = (uri: string, width: number, height: number) => {
      if (width > 0 && height > 0)
        handlers.current.onLoad?.({ nativeEvent: { source: { uri, width, height } } })
      else handlers.current.onError?.({ nativeEvent: { error: `failed to load ${uri}` } })
      handlers.current.onLoadEnd?.({ nativeEvent: {} })
    }
    useLayoutEffect(() => {
      if (uri) handlers.current.onLoadStart?.({ nativeEvent: {} })
      if (!nativeDecode || !uri) return
      const node = ref.current!.node
      imageListeners.set(node, (decodedURI, width, height) => {
        if (uri === decodedURI) report(uri, width, height)
      })
      return () => {
        imageListeners.delete(node)
      }
    }, [uri])
    return (
      <Image
        ref={ref}
        accessibility={nativeAccessibility({
          ...props,
          accessibilityRole: props.accessibilityRole ?? 'image',
        })}
        onAccessibilityAction={(event) =>
          accessibilityAction(props, event.action, ref.current)
        }
        source={uri}
        rnStyle={[
          props.style,
          {
            objectFit: undefined,
            resizeMode,
            tintColor: props.tintColor,
          },
        ]}
        onFrame={
          sources.length > 1 || props.onLayout
            ? ({ frame }) => {
                if (sources.length > 1)
                  setSize({ width: frame.width, height: frame.height })
                props.onLayout?.(nativeLayoutEvent(ref.current, frame))
              }
            : undefined
        }
        onLoad={
          nativeDecode
            ? undefined
            : (event) => report(uri ?? '', event.width, event.height)
        }
        onError={() => report(uri ?? '', 0, 0)}
      />
    )
  },
)
