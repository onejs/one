import { observeDrawing, type DrawingSignal } from '@one/runtime/globals/observe-drawing'
import { NativeLeaf, type PeachInstance } from '@one/runtime/web/react-client'
import { memo, useLayoutEffect, useRef, type CSSProperties } from 'react'
import type { Drawing, SkCanvas, SkPicture, SkPictureRecorder } from './drawingContract'
import type { StyleProp, ViewStyle } from 'react-native'

declare global {
  function __peachCall(op: 'drawingAPI'): Drawing
  function __peachCall(op: 'drawingAttach' | 'drawingDetach', node: bigint): void
  function __peachCall(op: 'drawingPicture', node: bigint, picture: SkPicture): void
}

let api: Drawing | undefined
// every host imports this module, and only drawing hosts answer drawingAPI, so
// the api loads on first use
const load = () => (api ??= __peachCall('drawingAPI'))

export const drawing: Drawing = {
  get Color() {
    return load().Color
  },
  get Data() {
    return load().Data
  },
  get FontMgr() {
    return load().FontMgr
  },
  get Image() {
    return load().Image
  },
  get ImageFilter() {
    return load().ImageFilter
  },
  get MaskFilter() {
    return load().MaskFilter
  },
  get Matrix() {
    return load().Matrix
  },
  get Paint() {
    return load().Paint
  },
  get ParagraphBuilder() {
    return load().ParagraphBuilder
  },
  get Path() {
    return load().Path
  },
  get PathBuilder() {
    return load().PathBuilder
  },
  get PathEffect() {
    return load().PathEffect
  },
  get PictureRecorder() {
    return load().PictureRecorder
  },
  get Point() {
    return load().Point
  },
  get RRectXY() {
    return load().RRectXY
  },
  get RuntimeEffect() {
    return load().RuntimeEffect
  },
  get Shader() {
    return load().Shader
  },
  get Surface() {
    return load().Surface
  },
  get Typeface() {
    return load().Typeface
  },
  get TypefaceFontProvider() {
    return load().TypefaceFontProvider
  },
  get XYWHRect() {
    return load().XYWHRect
  },
  get makeSystemTypeface() {
    return load().makeSystemTypeface
  },
}

type DrawingCanvasProps = {
  width: number
  height: number
  draw: (canvas: SkCanvas) => void
  signals: readonly DrawingSignal[]
  style?: StyleProp<ViewStyle> | CSSProperties
}

export const DrawingCanvas = memo(function DrawingCanvas({
  width,
  height,
  draw,
  signals,
  style,
}: DrawingCanvasProps) {
  const view = useRef<PeachInstance>(null)
  const recorderRef = useRef<SkPictureRecorder | null>(null)
  const frameRef = useRef<number | undefined>(undefined)
  const stateRef = useRef({ draw, width, height })
  useLayoutEffect(() => {
    const node = view.current!.node
    __peachCall('drawingAttach', node)
    return () => {
      if (frameRef.current !== undefined) {
        cancelAnimationFrame(frameRef.current)
        frameRef.current = undefined
      }
      recorderRef.current?.dispose()
      recorderRef.current = null
      __peachCall('drawingDetach', node)
    }
  }, [])
  useLayoutEffect(() => {
    stateRef.current = { draw, width, height }
    if (width <= 0 || height <= 0) return
    const node = view.current!.node
    let recorder = recorderRef.current
    if (!recorder) {
      recorder = drawing.PictureRecorder()
      recorderRef.current = recorder
    }
    if (frameRef.current !== undefined) {
      cancelAnimationFrame(frameRef.current)
      frameRef.current = undefined
    }
    draw(recorder.beginRecording(drawing.XYWHRect(0, 0, width, height)))
    const picture = recorder.finishRecordingAsPicture()
    __peachCall('drawingPicture', node, picture)
    picture.dispose()
  }, [draw, height, width])
  useLayoutEffect(() => {
    const paint = () => {
      frameRef.current = undefined
      const { draw: currentDraw, width: w, height: h } = stateRef.current
      if (w <= 0 || h <= 0 || !view.current) return
      let recorder = recorderRef.current
      if (!recorder) {
        recorder = drawing.PictureRecorder()
        recorderRef.current = recorder
      }
      currentDraw(recorder.beginRecording(drawing.XYWHRect(0, 0, w, h)))
      const picture = recorder.finishRecordingAsPicture()
      __peachCall('drawingPicture', view.current.node, picture)
      picture.dispose()
    }
    return observeDrawing(signals, () => {
      if (frameRef.current === undefined) {
        frameRef.current = requestAnimationFrame(paint)
      }
    })
  }, [signals])
  return <NativeLeaf ref={view} rnStyle={[{ pointerEvents: 'none' }, style]} />
})
