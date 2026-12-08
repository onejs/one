import { AVAudioEngine, AVAudioPCMBuffer, NSNotification_Name } from 'one/macos/AVFAudio'
import { AVCaptureDevice } from 'one/macos/AVFoundation'
import {
  Bundle,
  Locale,
  NSError,
  NotificationCenter,
  OperationQueue,
} from 'one/macos/Foundation'
import {
  SFSpeechAudioBufferRecognitionRequest,
  SFSpeechRecognizer,
} from 'one/macos/Speech'
import type { NativeError, SDKHandle } from '../sdk/wire'
import type {
  SpeechErrorCode,
  SpeechEvent,
  SpeechPermissionResponse,
  SpeechStartOptions,
} from './types'
import type { SFSpeechRecognitionResult, SFSpeechRecognitionTask } from 'one/macos/Speech'

interface Session {
  report: (event: SpeechEvent) => void
  engine?: AVAudioEngine
  request?: SFSpeechAudioBufferRecognitionRequest
  task?: SFSpeechRecognitionTask
  routeObserver?: SDKHandle
  recording: boolean
  committed: string
  transcript: string
}

let active: Session | undefined

function permission(): SpeechPermissionResponse {
  const speech = SFSpeechRecognizer.authorizationStatus()
  const microphone = AVCaptureDevice.authorizationStatus('audio')
  const restricted = speech === 'restricted' || microphone === 'restricted'
  if (restricted || speech === 'denied' || microphone === 'denied') {
    return { status: 'denied', granted: false, canAskAgain: false, restricted }
  }
  const granted = speech === 'authorized' && microphone === 'authorized'
  return {
    status: granted ? 'granted' : 'undetermined',
    granted,
    canAskAgain: true,
    restricted: false,
  }
}

async function requestPermissions(): Promise<SpeechPermissionResponse> {
  for (const key of [
    'NSSpeechRecognitionUsageDescription',
    'NSMicrophoneUsageDescription',
  ]) {
    if (!Bundle.main.object(key)) {
      throw new Error(
        `Speech.requestPermissions needs ${key}. Set native.app.speech and rebuild.`,
      )
    }
  }
  await new Promise((resolve) => AVCaptureDevice.requestAccess('audio', resolve))
  await new Promise((resolve) => SFSpeechRecognizer.requestAuthorization(resolve))
  return permission()
}

function stopAudio(session: Session) {
  if (!session.recording) return
  session.recording = false
  session.engine?.stop()
  session.engine?.inputNode.removeTap(0)
}

function end(session: Session, error?: SpeechErrorCode, message?: string) {
  if (active !== session) return
  active = undefined
  stopAudio(session)
  if (session.routeObserver)
    NotificationCenter.default.removeObserver(session.routeObserver)
  session.task?.cancel()
  if (error)
    session.report({ type: 'error', transcript: session.transcript, error, message })
  else session.report({ type: 'end', transcript: session.transcript })
}

function receiveResult(session: Session, result: SFSpeechRecognitionResult) {
  const segment = result.bestTranscription.formattedString
  const text =
    !session.committed || segment.startsWith(session.committed)
      ? segment
      : segment
        ? `${session.committed} ${segment}`
        : session.committed
  if (text !== session.transcript) {
    session.transcript = text
    session.report({ type: 'transcript', transcript: text })
  }
  if (result.isFinal) end(session)
  else if (result.speechRecognitionMetadata) session.committed = text
}

function receiveError(session: Session, error: NativeError) {
  const native = new NSError(error.$handle)
  switch (native.code) {
    case 1110:
    case 301:
      return end(session)
    case 102:
    case 201:
    case 300:
      return end(
        session,
        'service-not-allowed',
        'Dictation is disabled or its speech model failed to load.',
      )
    case 1100:
      return end(session, 'busy', 'Another speech recognition request is running.')
    case 1101:
    case 1107:
      return end(
        session,
        'network',
        'The connection to the speech service was interrupted.',
      )
    case 1700:
      return end(session, 'not-allowed', 'Speech recognition is not authorized.')
    case 203:
      return end(session, 'audio-capture', native.localizedDescription)
    default:
      return end(session, 'unknown', native.localizedDescription)
  }
}

function begin(session: Session, options: SpeechStartOptions) {
  if (active !== session) return
  const locale = options.lang ? Locale.initIdentifier(options.lang) : Locale.current
  const recognizer = SFSpeechRecognizer.initLocale(locale)
  if (!recognizer)
    return end(
      session,
      'language-not-supported',
      `Speech recognition does not support ${locale.identifier}.`,
    )
  if (!recognizer.isAvailable)
    return end(
      session,
      'service-not-allowed',
      'Speech recognition is unavailable right now.',
    )
  if (!permission().granted)
    return end(
      session,
      'not-allowed',
      'Dictation needs microphone and speech recognition permission.',
    )
  if (!AVCaptureDevice.defaultFor('audio'))
    return end(session, 'audio-capture', 'No microphone is available.')

  try {
    const engine = (session.engine = AVAudioEngine.init())
    const request = (session.request = SFSpeechAudioBufferRecognitionRequest.init())
    request.addsPunctuation = true
    request.shouldReportPartialResults = true
    request.taskHint = 'dictation'
    request.contextualStrings = options.contextualStrings ?? []

    const input = engine.inputNode
    const format = input.outputFormat(0)
    if (!format.sampleRate || !format.channelCount)
      return end(session, 'audio-capture', 'No microphone is available.')
    const framesPerBuffer = Math.ceil(format.sampleRate / 10)
    input.installAudioTap(0, framesPerBuffer, format, (buffer) => {
      if (active === session && session.recording)
        request.append(AVAudioPCMBuffer.initCopying63595(buffer))
    })
    session.recording = true
    engine.prepare()
    engine.start()
    session.routeObserver = NotificationCenter.default.addObserver(
      NSNotification_Name.AVAudioEngineConfigurationChange,
      engine,
      OperationQueue.main,
      () =>
        end(session, 'interrupted', 'Dictation stopped because the audio route changed.'),
    )
    session.task = recognizer.recognitionTaskWithResultHandler(
      request,
      (result, error) => {
        if (active !== session) return
        if (result) receiveResult(session, result)
        else if (error) receiveError(session, error)
      },
    )
  } catch (error) {
    return end(
      session,
      'audio-capture',
      error instanceof Error ? error.message : String(error),
    )
  }
  session.report({ type: 'start', transcript: '' })
}

function abort() {
  const session = active
  if (!session) return
  active = undefined
  stopAudio(session)
  if (session.routeObserver)
    NotificationCenter.default.removeObserver(session.routeObserver)
  session.task?.cancel()
}

const backend = {
  isAvailable: () => SFSpeechRecognizer.init()?.isAvailable ?? false,
  async getPermissions() {
    return permission()
  },
  requestPermissions,
  start(options: SpeechStartOptions, report: (event: SpeechEvent) => void) {
    abort()
    const session = (active = { report, recording: false, committed: '', transcript: '' })
    queueMicrotask(() => begin(session, options))
  },
  stop() {
    const session = active
    if (!session) return
    if (!session.request) return end(session)
    stopAudio(session)
    session.request.endAudio()
  },
  abort,
}

export function speechNative() {
  return backend
}
