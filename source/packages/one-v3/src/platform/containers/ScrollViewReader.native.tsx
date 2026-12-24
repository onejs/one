import { useState, type ElementRef, type ReactNode } from 'react'
import {
  InsideContainer,
  assertOneNativeChildren,
  swiftStyleProps,
} from '../containerShared.native'
import {
  unitPoints,
  type ScrollViewProxy,
  type ScrollViewReaderProps,
  type UnitPoint,
} from '../listTypes'
import NativeScrollViewReader, {
  Commands as ScrollViewReaderCommands,
} from '../specs/OneNativeScrollViewReaderNativeComponent.native'
import { viewportStyle } from '../viewportStyle.native'

function unitPoint(anchor: UnitPoint): { x: number; y: number } {
  if (typeof anchor === 'string') {
    if (!Object.hasOwn(unitPoints, anchor))
      throw new Error(
        `Swift.ScrollViewProxy.scrollTo anchor must be a UnitPoint: one of ${Object.keys(unitPoints).join(', ')}, or { x, y }`,
      )
    return unitPoints[anchor]
  }
  if (
    typeof anchor !== 'object' ||
    !Number.isFinite(anchor.x) ||
    !Number.isFinite(anchor.y)
  )
    throw new Error(
      'Swift.ScrollViewProxy.scrollTo anchor { x, y } must be finite numbers',
    )
  return anchor
}

function scrollViewReader() {
  let host: ElementRef<typeof NativeScrollViewReader> | null = null
  let building = false
  const proxy: ScrollViewProxy = {
    scrollTo(id, anchor) {
      if (building)
        throw new Error(
          'Swift.ScrollViewProxy.scrollTo cannot run while iOS.ScrollViewReader builds its content; call it from an event handler or effect',
        )
      if (typeof id !== 'string')
        throw new Error(
          'Swift.ScrollViewProxy.scrollTo id must be a string matching a swiftStyle.id',
        )
      const point = anchor == null ? null : unitPoint(anchor)
      if (!host)
        throw new Error(
          'Swift.ScrollViewProxy.scrollTo needs its iOS.ScrollViewReader mounted',
        )
      ScrollViewReaderCommands.scrollTo(
        host,
        id,
        point !== null,
        point?.x ?? 0,
        point?.y ?? 0,
      )
    },
  }
  return {
    attach(element: ElementRef<typeof NativeScrollViewReader> | null) {
      host = element
    },
    build(content: (proxy: ScrollViewProxy) => ReactNode) {
      building = true
      try {
        return content(proxy)
      } finally {
        building = false
      }
    },
  }
}

export function ScrollViewReader({
  children,
  style,
  swiftStyle,
  ...props
}: ScrollViewReaderProps) {
  const [reader] = useState(scrollViewReader)
  if (typeof children !== 'function')
    throw new Error(
      'iOS.ScrollViewReader takes a render function of its proxy; pass (proxy) => content',
    )
  const content = reader.build(children)
  assertOneNativeChildren(content, 'iOS.ScrollViewReader')
  return (
    <NativeScrollViewReader
      {...props}
      {...swiftStyleProps(swiftStyle)}
      ref={(element) => reader.attach(element)}
      style={viewportStyle(style)}
    >
      <InsideContainer value={true}>{content}</InsideContainer>
    </NativeScrollViewReader>
  )
}
