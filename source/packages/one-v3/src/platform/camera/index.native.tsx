import { requireNativeValue } from '@one/runtime/value/client'
import { PeachInstance } from '@one/runtime/web/react-client'
import {
  useEffect,
  useImperativeHandle,
  useLayoutEffect,
  useRef,
  useState,
  type Ref,
} from 'react'
import NativeCamera, { Commands } from '../specs/OneNativeCameraNativeComponent.native'
import { nativeViewProps } from '../viewAttributes'
import { checkFrameWidth, processorWorker } from './frameProcessor'
import { cameraPlatform } from './runtime.native'
import type {
  CameraCapturedPicture,
  CameraCodeType,
  CameraRecording,
  CameraTake,
  CameraState,
  CameraProps,
  CameraHandle,
} from './types'

export type {
  CameraCapturedPicture,
  CameraCode,
  CameraCodeType,
  CameraFacing,
  CameraFrame,
  CameraFlashMode,
  CameraPictureOptions,
  CameraState,
  CameraProps,
  CameraHandle,
  CameraRecording,
  CameraTake,
} from './types'

type PendingPicture = {
  resolve: (picture: CameraCapturedPicture) => void
  reject: (error: Error) => void
  base64: boolean
}

declare global {
  // core-abi/ios/globals.ts: a dedicated worker for a 'use background' module
  var __oneBackgroundWorker: (module: string) => Worker
}

type FrameReply<Result> = { ok: true; value: Result } | { ok: false; error: string }

// a processor worker's frames come from the native camera through this channel
let nextFrameChannel = 1
function allocateFrameChannel() {
  return nextFrameChannel++
}

let nextRequestId = 1
function allocateRequestId() {
  return nextRequestId++
}

function codedError(code: string, message: string) {
  return Object.assign(new Error(message), { code })
}

// native failures arrive as "<code>: <message>", the same form nitro rejects with.
function nativeError(value: string) {
  const coded = /^((?:E|ERR)_[A-Z0-9_]+): ([\s\S]*)$/.exec(value)
  return coded ? codedError(coded[1], coded[2]) : new Error(value)
}

function cameraState(value: string): CameraState {
  switch (value) {
    case 'inactive':
    case 'permission-required':
    case 'unavailable':
    case 'ready':
    case 'unsupported':
    case 'failed':
      return value
    default:
      throw new Error(`Camera received an unknown native state: ${value}`)
  }
}

function isCodeType(value: string): value is CameraCodeType {
  switch (value) {
    case 'qr':
    case 'ean13':
    case 'ean8':
    case 'upce':
    case 'code128':
    case 'code39':
    case 'code93':
    case 'pdf417':
    case 'aztec':
    case 'dataMatrix':
      return true
    default:
      return false
  }
}

function codeType(value: string): CameraCodeType {
  if (!isCodeType(value))
    throw new Error(`Camera received an unknown code type: ${value}`)
  return value
}

export function Camera<Result = unknown>({
  active = true,
  facing = 'back',
  codeTypes = ['qr'],
  flash = 'off',
  torch = false,
  zoom = 0,
  fps,
  hdr = false,
  stabilization = 'off',
  onStateChange,
  onCodeScanned,
  frameProcessor,
  frameWidth = 480,
  onFrameResult,
  ref,
  ...viewProps
}: CameraProps<Result> & { ref?: Ref<CameraHandle> }) {
  if (cameraPlatform !== 'ios' && cameraPlatform !== 'android')
    throw new Error('Camera requires a native build')
  if (typeof active !== 'boolean') throw new TypeError('Camera.active must be a boolean')
  if (facing !== 'back' && facing !== 'front') {
    throw new TypeError('Camera.facing must be back or front')
  }
  if (!Array.isArray(codeTypes) || codeTypes.some((type) => !isCodeType(type))) {
    throw new TypeError('Camera.codeTypes contains an unsupported code type')
  }
  if (flash !== 'off' && flash !== 'on' && flash !== 'auto') {
    throw new TypeError('Camera.flash must be off, on or auto')
  }
  if (typeof torch !== 'boolean') {
    throw new TypeError('Camera.torch must be a boolean')
  }
  if (typeof zoom === 'number' && !(zoom >= 0 && zoom <= 1)) {
    throw new RangeError('Camera.zoom must be between 0 and 1')
  }
  if (fps !== undefined && (!Number.isFinite(fps) || fps <= 0))
    throw new RangeError('Camera.fps must be a positive finite number')
  if (typeof hdr !== 'boolean') throw new TypeError('Camera.hdr must be a boolean')
  if (
    stabilization !== 'off' &&
    stabilization !== 'standard' &&
    stabilization !== 'cinematic'
  )
    throw new TypeError('Camera.stabilization must be off, standard or cinematic')
  const processor = processorWorker(frameProcessor)
  checkFrameWidth(frameWidth)
  const zoomSource = typeof zoom === 'number' ? null : requireNativeValue(zoom)
  const nativeRef = useRef<React.ElementRef<typeof NativeCamera>>(null)
  const pending = useRef(new Map<number, PendingPicture>())
  // native answers a take's start request twice: once started, then with its movie or error
  const take = useRef<{
    id: number
    started: boolean
    done: boolean
    start: { resolve: () => void; reject: (error: Error) => void }
    finish: {
      resolve: (recording: CameraRecording) => void
      reject: (error: Error) => void
    }
    finished: Promise<CameraRecording>
  }>(null)
  const [binding, setBinding] = useState<{ source: typeof zoomSource; id: string }>()
  useLayoutEffect(() => {
    if (!zoomSource) return
    const host = nativeRef.current
    if (!(host instanceof PeachInstance))
      throw new Error('Camera zoom values require a One host')
    const core = host.container.core
    const { id } = zoomSource.attach(core)
    setBinding({ source: zoomSource, id: String(id) })
    return () => zoomSource.detach(core)
  }, [zoomSource])

  const frameResult = useRef(onFrameResult)
  useLayoutEffect(() => {
    frameResult.current = onFrameResult
  })
  // the native camera sends frames only while the worker waits for one, so it drops the rest.
  // the worker starts once the camera is ready, when the host can hand it frames
  const [ready, setReady] = useState(false)
  const [frameChannel, setFrameChannel] = useState(0)
  useEffect(() => {
    if (!processor || !ready) return
    const channel = allocateFrameChannel()
    const worker = globalThis.__oneBackgroundWorker(processor)
    worker.onmessage = ({ data }: MessageEvent<FrameReply<Result>>) => {
      if (data.ok) frameResult.current?.(data.value)
      else reportError(new Error(data.error))
    }
    worker.postMessage({ channel, width: frameWidth })
    setFrameChannel(channel)
    return () => {
      worker.terminate()
      setFrameChannel(0)
    }
  }, [processor, frameWidth, ready])

  useEffect(() => {
    const requests = pending.current
    return () => {
      const error = codedError('E_CAMERA_UNMOUNTED', 'Camera unmounted during capture')
      for (const request of requests.values()) request.reject(error)
      requests.clear()
      const current = take.current
      if (current && !current.done) {
        current.done = true
        if (!current.started) current.start.reject(error)
        current.finish.reject(error)
      }
    }
  }, [])

  useImperativeHandle(
    ref,
    () => ({
      takePicture(options = {}) {
        const { quality = 1, base64 = false } = options
        if (typeof quality !== 'number' || !(quality >= 0 && quality <= 1))
          return Promise.reject(
            new RangeError('takePicture quality must be a number from 0 to 1'),
          )
        if (typeof base64 !== 'boolean')
          return Promise.reject(new TypeError('takePicture base64 must be a boolean'))
        const view = nativeRef.current
        if (!view)
          return Promise.reject(codedError('E_CAMERA_UNMOUNTED', 'Camera is not mounted'))
        const requestId = allocateRequestId()
        return new Promise<CameraCapturedPicture>((resolve, reject) => {
          pending.current.set(requestId, { resolve, reject, base64 })
          Commands.takePicture(view, requestId, quality, base64)
        })
      },
      startRecording({ audio = false } = {}) {
        const view = nativeRef.current
        if (typeof audio !== 'boolean')
          return Promise.reject(new TypeError('startRecording audio must be a boolean'))
        if (!view)
          return Promise.reject(codedError('E_CAMERA_UNMOUNTED', 'Camera is not mounted'))
        if (take.current && !take.current.done)
          return Promise.reject(
            codedError('E_CAMERA_RECORD', 'Camera is already recording'),
          )
        const id = allocateRequestId()
        let finish!: NonNullable<typeof take.current>['finish']
        const finished = new Promise<CameraRecording>((resolve, reject) => {
          finish = { resolve, reject }
        })
        // an app that only awaits stopRecording() never sees an unhandled rejection
        finished.catch(() => {})
        return new Promise<CameraTake>((resolve, reject) => {
          take.current = {
            id,
            started: false,
            done: false,
            start: { resolve: () => resolve({ finished }), reject },
            finish,
            finished,
          }
          Commands.startRecording(view, id, audio)
        })
      },
      stopRecording() {
        const view = nativeRef.current
        const current = take.current
        if (!view)
          return Promise.reject(codedError('E_CAMERA_UNMOUNTED', 'Camera is not mounted'))
        if (!current)
          return Promise.reject(codedError('E_CAMERA_RECORD', 'Camera is not recording'))
        if (!current.done) Commands.stopRecording(view, current.id)
        return current.finished
      },
    }),
    [],
  )

  return (
    <NativeCamera
      {...nativeViewProps(viewProps)}
      ref={nativeRef}
      active={active}
      facing={facing}
      codeTypes={[...new Set(codeTypes)]}
      flash={flash}
      enableTorch={torch}
      zoom={typeof zoom === 'number' ? zoom : 0}
      zoomValue={binding?.source === zoomSource ? binding.id : undefined}
      fps={fps}
      hdr={hdr}
      stabilization={stabilization}
      frameChannel={frameChannel}
      onNativeCameraState={({ nativeEvent }) => {
        const state = cameraState(nativeEvent.state)
        if (state === 'ready') setReady(true)
        onStateChange?.(state)
      }}
      onNativeCameraCode={({ nativeEvent }) =>
        onCodeScanned?.({
          type: codeType(nativeEvent.type),
          data: nativeEvent.data,
          ...(nativeEvent.bounds && { bounds: nativeEvent.bounds }),
        })
      }
      onNativeCameraPicture={({ nativeEvent }) => {
        const request = pending.current.get(nativeEvent.requestId)
        if (!request) return
        pending.current.delete(nativeEvent.requestId)
        if (nativeEvent.error) {
          request.reject(nativeError(nativeEvent.error))
          return
        }
        request.resolve({
          uri: nativeEvent.uri,
          width: nativeEvent.width,
          height: nativeEvent.height,
          format: 'jpg',
          ...(request.base64 ? { base64: nativeEvent.base64 } : {}),
        })
      }}
      onNativeCameraRecording={({ nativeEvent }) => {
        const current = take.current
        if (current?.id !== nativeEvent.requestId || current.done) return
        const error = nativeEvent.error ? nativeError(nativeEvent.error) : null
        if (!current.started) {
          if (!error) {
            current.started = true
            current.start.resolve()
            return
          }
          current.start.reject(error)
        }
        current.done = true
        if (error) current.finish.reject(error)
        else
          current.finish.resolve({
            uri: nativeEvent.uri,
            duration: nativeEvent.duration,
            width: nativeEvent.width,
            height: nativeEvent.height,
          })
      }}
    />
  )
}
