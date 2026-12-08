import { useEffect, useImperativeHandle, useLayoutEffect, useRef, type Ref } from 'react'
import { viewAttributes } from '../viewAttributes'
import { domStyle } from '../web/DomView'
import { checkFrameWidth, processorWorker } from './frameProcessor'
import type { CameraCodeType, CameraHandle, CameraProps, CameraState } from './types'

export type {
  CameraCapturedPicture,
  CameraCode,
  CameraFrame,
  CameraCodeType,
  CameraFacing,
  CameraFlashMode,
  CameraHandle,
  CameraPictureOptions,
  CameraProps,
  CameraState,
} from './types'

// the browser's barcode formats for ours
const PAIRS: readonly (readonly [CameraCodeType, string])[] = [
  ['qr', 'qr_code'],
  ['ean13', 'ean_13'],
  ['ean8', 'ean_8'],
  ['upce', 'upc_e'],
  ['code128', 'code_128'],
  ['code39', 'code_39'],
  ['code93', 'code_93'],
  ['pdf417', 'pdf417'],
  ['aztec', 'aztec'],
  ['dataMatrix', 'data_matrix'],
]
const FORMATS = new Map(PAIRS)
const CODE_TYPES = new Map(PAIRS.map(([type, format]) => [format, type]))

type DetectedBarcode = { format: string; rawValue: string }
type BarcodeDetectorLike = {
  detect(source: CanvasImageSource): Promise<DetectedBarcode[]>
}
type BarcodeDetectorClass = new (options: { formats: string[] }) => BarcodeDetectorLike
type TrackCapabilities = MediaTrackCapabilities & {
  torch?: boolean
  zoom?: { min: number; max: number }
}

function isDetectorClass(value: unknown): value is BarcodeDetectorClass {
  return typeof value === 'function'
}

function barcodeDetector() {
  const value: unknown = Reflect.get(globalThis, 'BarcodeDetector')
  return isDetectorClass(value) ? value : undefined
}

type TrackProcessorClass = new (init: {
  track: MediaStreamTrack
  maxBufferSize: number
}) => { readable: ReadableStream }

function isTrackProcessorClass(value: unknown): value is TrackProcessorClass {
  return typeof value === 'function'
}

type FrameReply<Result> =
  | { ready: true }
  | { ok: true; value: Result }
  | { ok: false; error: string }

// hands the camera's frames to the processor's worker, which drops them while it is busy
function processFrames<Result>(
  module: string,
  track: MediaStreamTrack,
  element: HTMLVideoElement,
  width: number,
  reply: (data: Exclude<FrameReply<Result>, { ready: true }>) => void,
) {
  const worker = new Worker(module, { type: 'module' })
  let feed = 0
  let wanted = false
  worker.onmessage = ({ data }: MessageEvent<FrameReply<Result>>) => {
    if ('ready' in data) wanted = true
    else reply(data)
  }
  const TrackProcessor: unknown = Reflect.get(globalThis, 'MediaStreamTrackProcessor')
  if (isTrackProcessorClass(TrackProcessor)) {
    // the browser drops frames while the worker is busy; the page's thread never sees them
    const { readable } = new TrackProcessor({ track, maxBufferSize: 1 })
    worker.postMessage({ frames: readable, width }, [readable])
  } else {
    const copy = track.clone()
    try {
      // safari has the track processor in workers only
      worker.postMessage({ track: copy, width }, [copy])
    } catch {
      copy.stop()
      // without one, a page callback for each frame hands one over whenever the worker asks
      const send = (_: number, { mediaTime }: VideoFrameCallbackMetadata) => {
        feed = element.requestVideoFrameCallback(send)
        if (!wanted) return
        wanted = false
        const frame = new VideoFrame(element, {
          timestamp: Math.round(mediaTime * 1_000_000),
        })
        worker.postMessage({ frame }, [frame])
      }
      feed = element.requestVideoFrameCallback(send)
      worker.postMessage({ posted: true, width })
    }
  }
  return () => {
    worker.terminate()
    if (feed) element.cancelVideoFrameCallback(feed)
  }
}

function failureState(error: unknown): CameraState {
  const name = error instanceof DOMException ? error.name : ''
  if (name === 'NotAllowedError' || name === 'SecurityError') return 'permission-required'
  if (name === 'NotFoundError' || name === 'OverconstrainedError') return 'unavailable'
  return 'failed'
}

// a <video> of the device camera; codes come from the browser's BarcodeDetector,
// which reports 'unsupported' through onStateChange where the browser has none
export function Camera<Result = unknown>({
  active = true,
  facing = 'back',
  codeTypes = ['qr'],
  torch = false,
  zoom = 0,
  fps,
  hdr: _hdr,
  stabilization: _stabilization,
  onStateChange,
  onCodeScanned,
  frameProcessor,
  frameWidth = 480,
  onFrameResult,
  style,
  ref,
  ...attributes
}: CameraProps<Result> & { ref?: Ref<CameraHandle> }) {
  const video = useRef<HTMLVideoElement>(null)
  const track = useRef<MediaStreamTrack | null>(null)
  const recording = useRef<{
    recorder: MediaRecorder
    chunks: Blob[]
    microphone: MediaStream | null
    started: number
    ended: Promise<number>
  } | null>(null)
  const latest = useRef({ onStateChange, onCodeScanned, onFrameResult })
  useLayoutEffect(() => {
    latest.current = { onStateChange, onCodeScanned, onFrameResult }
  })
  const processor = processorWorker(frameProcessor)
  checkFrameWidth(frameWidth)
  const formats = [...new Set(codeTypes)].flatMap((type) => FORMATS.get(type) ?? [])
  const codeKey = formats.join(',')

  useEffect(() => {
    const element = video.current
    const report = (state: CameraState) => latest.current.onStateChange?.(state)
    if (!active) {
      report('inactive')
      return
    }
    if (
      !element ||
      typeof navigator === 'undefined' ||
      !navigator.mediaDevices?.getUserMedia
    ) {
      report('unsupported')
      return
    }
    let stopped = false
    let stream: MediaStream | null = null
    let frame = 0
    let stopProcessing: (() => void) | undefined
    navigator.mediaDevices
      .getUserMedia({
        video: {
          facingMode: facing === 'front' ? 'user' : 'environment',
          frameRate: fps,
        },
        audio: false,
      })
      .then(async (opened) => {
        stream = opened
        if (stopped) return opened.getTracks().forEach((each) => each.stop())
        track.current = opened.getVideoTracks()[0] ?? null
        element.srcObject = opened
        await element.play()
        report('ready')
        if (processor && track.current)
          stopProcessing = processFrames<Result>(
            processor,
            track.current,
            element,
            frameWidth,
            (data) => {
              if (data.ok) latest.current.onFrameResult?.(data.value)
              else reportError(new Error(data.error))
            },
          )
        const Detector = barcodeDetector()
        if (!Detector || !codeKey) return
        const detector = new Detector({ formats: codeKey.split(',') })
        // the detector runs at most once at a time and only reports a code that changed
        let busy = false
        let last = ''
        const scan = () => {
          if (stopped) return
          frame = element.requestVideoFrameCallback(scan)
          if (busy) return
          busy = true
          detector
            .detect(element)
            .then((codes) => {
              const code = codes[0]
              const type = code && CODE_TYPES.get(code.format)
              const key = type ? type + ':' + code.rawValue : ''
              if (type && key !== last)
                latest.current.onCodeScanned?.({ type, data: code.rawValue })
              last = key
            })
            .finally(() => {
              busy = false
            })
        }
        frame = element.requestVideoFrameCallback(scan)
      })
      .catch((error: unknown) => {
        if (!stopped) report(failureState(error))
      })
    return () => {
      stopped = true
      stopProcessing?.()
      if (frame) element.cancelVideoFrameCallback(frame)
      stream?.getTracks().forEach((each) => each.stop())
      track.current = null
      element.srcObject = null
    }
  }, [active, facing, fps, codeKey, processor, frameWidth])

  useEffect(() => {
    const current = track.current
    if (!current) return
    const capabilities: TrackCapabilities = current.getCapabilities?.() ?? {}
    const advanced: Record<string, number | boolean>[] = []
    if (capabilities.torch) advanced.push({ torch })
    if (capabilities.zoom)
      advanced.push({
        zoom:
          capabilities.zoom.min +
          (capabilities.zoom.max - capabilities.zoom.min) *
            Math.min(1, Math.max(0, typeof zoom === 'number' ? zoom : zoom.get())),
      })
    if (advanced.length) void current.applyConstraints({ advanced })
  })

  useImperativeHandle(
    ref,
    () => ({
      async startRecording({ audio = false } = {}) {
        if (typeof audio !== 'boolean')
          throw new TypeError('startRecording audio must be a boolean')
        const source = video.current?.srcObject
        if (!(source instanceof MediaStream) || !video.current?.videoWidth)
          throw new Error('Camera is not ready')
        if (recording.current) throw new Error('Camera is already recording')
        const microphone = audio
          ? await navigator.mediaDevices.getUserMedia({ audio: true })
          : null
        const recorder = new MediaRecorder(
          new MediaStream([
            ...source.getVideoTracks(),
            ...(microphone?.getAudioTracks() ?? []),
          ]),
        )
        const chunks: Blob[] = []
        recorder.ondataavailable = (event) => {
          if (event.data.size) chunks.push(event.data)
        }
        // the recorder also stops by itself when the camera turns off
        const ended = new Promise<number>((resolve) => {
          recorder.onstop = () => resolve(performance.now())
        })
        await new Promise<void>((resolve, reject) => {
          recorder.onstart = () => resolve()
          recorder.onerror = () => reject(new Error('Camera could not start recording'))
          recorder.start()
        })
        recording.current = {
          recorder,
          chunks,
          microphone,
          started: performance.now(),
          ended,
        }
      },
      async stopRecording() {
        const current = recording.current
        if (!current) throw new Error('Camera is not recording')
        recording.current = null
        const width = video.current?.videoWidth ?? 0
        const height = video.current?.videoHeight ?? 0
        if (current.recorder.state !== 'inactive') current.recorder.stop()
        const ended = await current.ended
        current.microphone?.getTracks().forEach((each) => each.stop())
        return {
          uri: URL.createObjectURL(
            new Blob(current.chunks, { type: current.recorder.mimeType }),
          ),
          duration: (ended - current.started) / 1000,
          width,
          height,
        }
      },
      async takePicture(options = {}) {
        const { quality = 1, base64 = false } = options
        if (typeof quality !== 'number' || !(quality >= 0 && quality <= 1))
          throw new RangeError('takePicture quality must be a number from 0 to 1')
        const element = video.current
        if (!element?.videoWidth) throw new Error('Camera is not ready')
        const canvas = document.createElement('canvas')
        canvas.width = element.videoWidth
        canvas.height = element.videoHeight
        canvas.getContext('2d')!.drawImage(element, 0, 0)
        const blob = await new Promise<Blob | null>((resolve) =>
          canvas.toBlob(resolve, 'image/jpeg', quality),
        )
        if (!blob) throw new Error('Camera could not encode the picture')
        return {
          uri: URL.createObjectURL(blob),
          width: canvas.width,
          height: canvas.height,
          format: 'jpg',
          ...(base64
            ? { base64: canvas.toDataURL('image/jpeg', quality).split(',')[1] }
            : {}),
        }
      },
    }),
    [],
  )

  return (
    <video
      ref={video}
      {...viewAttributes(attributes)}
      muted
      playsInline
      style={{
        objectFit: 'cover',
        transform: facing === 'front' ? 'scaleX(-1)' : undefined,
        ...domStyle(style),
      }}
    />
  )
}
