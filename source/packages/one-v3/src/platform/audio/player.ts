import { audioEqualizerFrequencies, readEqualizer } from './equalizer'
import { createPlayerEvents } from './events'
import { claimNowPlaying, moveNowPlayingElement, releaseNowPlaying } from './nowPlaying'
import {
  assertCrossOrigin,
  assertFlag,
  assertPitchQuality,
  assertRate,
  assertSeconds,
  assertTolerance,
  assertPan,
  assertVolume,
  normalizeSource,
  rateError,
  resolveUpdateInterval,
} from './validate'
import type { AudioNowPlayingInfo, PitchCorrectionQuality } from './contracts'
import type {
  AudioEqualizer,
  AudioEvents,
  AudioListenerArgs,
  AudioPlayer as AudioPlayerShape,
  AudioPlayerOptions,
  AudioPlayerSubscription,
  AudioSource,
  AudioStatus,
} from './types'

export type * from './types'

// player instances on web, over one html audio element each. headers and
// pitch quality have no web equivalent: headers are ignored, the quality is
// validated and ignored.

let audioContext: AudioContext | undefined

function resumeAudioContext(context: AudioContext): void {
  if (context.state === 'suspended') void context.resume().catch(() => {})
}

export class AudioPlayer implements AudioPlayerShape {
  private element: HTMLAudioElement
  private playerId: string
  private removed = false
  private events: ReturnType<typeof createPlayerEvents>
  private buffering = false
  private finished = false
  private failure: string | null = null
  private elementListeners = new AbortController()
  private samplingEnabled = false
  private sourceNode: MediaElementAudioSourceNode | undefined
  private outputNode: AudioNode | undefined
  private equalizer: AudioEqualizer | undefined
  private equalizerNodes: { preamp: GainNode; filters: BiquadFilterNode[] } | undefined
  private panValue = 0
  private panNode: StereoPannerNode | undefined
  private wiring = ''
  private analyser: AnalyserNode | undefined
  private samplingFrame: number | undefined

  // obtain through Audio.createPlayer().
  constructor(element: HTMLAudioElement, id: string, updateIntervalMs: number) {
    this.element = element
    this.playerId = id
    this.events = createPlayerEvents(() => this.getStatus(), updateIntervalMs)
    this.observeElement()
  }

  private observeElement(): void {
    const {
      element,
      elementListeners: { signal },
    } = this
    element.addEventListener(
      'waiting',
      () => {
        this.buffering = true
      },
      { signal },
    )
    element.addEventListener(
      'playing',
      () => {
        this.buffering = false
        this.failure = null
        this.startSampling()
      },
      { signal },
    )
    element.addEventListener(
      'canplay',
      () => {
        this.buffering = false
      },
      { signal },
    )
    element.addEventListener('pause', () => this.stopSampling(), { signal })
    element.addEventListener(
      'ended',
      () => {
        this.finished = true
        this.stopSampling()
      },
      { signal },
    )
    element.addEventListener(
      'error',
      () => {
        this.failure = element.error?.message || 'audio playback failed'
        this.stopSampling()
      },
      { signal },
    )
  }

  get id(): string {
    return this.playerId
  }

  get currentTime(): number {
    this.assertUsable('currentTime')
    return this.element.currentTime
  }

  get duration(): number {
    this.assertUsable('duration')
    const duration = this.element.duration
    return Number.isFinite(duration) ? duration : 0
  }

  get playing(): boolean {
    this.assertUsable('playing')
    return !this.element.paused && !this.element.ended
  }

  get paused(): boolean {
    this.assertUsable('paused')
    return this.isLoaded && !this.playing
  }

  get isLoaded(): boolean {
    this.assertUsable('isLoaded')
    return this.element.readyState >= 2
  }

  get isBuffering(): boolean {
    this.assertUsable('isBuffering')
    return this.buffering
  }

  get isAudioSamplingSupported(): boolean {
    return (
      !this.removed &&
      typeof AudioContext !== 'undefined' &&
      this.canSampleSource(this.element.getAttribute('src') ?? undefined)
    )
  }

  setAudioSamplingEnabled(enabled: boolean): void {
    assertFlag(enabled, 'AudioPlayer.setAudioSamplingEnabled')
    if (this.removed || this.samplingEnabled === enabled) return
    this.samplingEnabled = enabled
    if (enabled) {
      if (this.playing) this.startSampling()
    } else {
      this.stopSampling()
      if (this.analyser) this.outputNode?.disconnect(this.analyser)
      this.analyser = undefined
    }
  }

  private canSampleSource(uri: string | undefined): boolean {
    if (!uri || this.element.crossOrigin !== null) return true
    const url = URL.parse(uri, document.baseURI)
    return url?.protocol === 'data:' || url?.origin === location.origin
  }

  setEqualizer(settings: AudioEqualizer): void {
    this.assertUsable('setEqualizer')
    this.equalizer = readEqualizer(settings)
    if (this.sourceNode || this.playing) this.connectAudio()
  }

  private connectAudio(): void {
    const equalizer = this.equalizer?.enabled ? this.equalizer : undefined
    if (
      (!this.sourceNode &&
        !equalizer &&
        this.panValue === 0 &&
        !this.panNode &&
        !this.samplingEnabled) ||
      !this.isAudioSamplingSupported
    )
      return
    const context = (audioContext ??= new AudioContext())
    resumeAudioContext(context)
    const source = (this.sourceNode ??= context.createMediaElementSource(this.element))
    if (equalizer) {
      if (!this.equalizerNodes) {
        const preamp = context.createGain()
        let previous: AudioNode = preamp
        const filters = audioEqualizerFrequencies.map((hz) => {
          const filter = context.createBiquadFilter()
          filter.type = 'peaking'
          filter.frequency.value = hz
          filter.Q.value = Math.SQRT2
          previous.connect(filter)
          previous = filter
          return filter
        })
        this.equalizerNodes = { preamp, filters }
      }
      const { preamp, filters } = this.equalizerNodes
      preamp.gain.value = 10 ** (equalizer.preamp / 20)
      for (const [index, filter] of filters.entries()) {
        filter.gain.value =
          audioEqualizerFrequencies[index]! < context.sampleRate / 2
            ? equalizer.gains[index]!
            : 0
      }
    }
    // once created the panner stays in the graph, so centering it never rewires.
    if (this.panValue !== 0 || this.panNode) {
      this.panNode ??= context.createStereoPanner()
      this.panNode.pan.value = this.panValue
    }
    const wiring = `${equalizer ? 'eq' : ''}${this.panNode ? 'pan' : ''}`
    if (!this.outputNode || wiring !== this.wiring) {
      source.disconnect()
      this.equalizerNodes?.filters.at(-1)?.disconnect()
      this.panNode?.disconnect()
      let tail: AudioNode = source
      if (equalizer) {
        source.connect(this.equalizerNodes!.preamp)
        tail = this.equalizerNodes!.filters.at(-1)!
      }
      if (this.panNode) {
        tail.connect(this.panNode)
        tail = this.panNode
      }
      tail.connect(context.destination)
      if (this.analyser) tail.connect(this.analyser)
      this.outputNode = tail
      this.wiring = wiring
    }
    if (this.samplingEnabled && !this.analyser) {
      this.analyser = context.createAnalyser()
      this.analyser.fftSize = 2048
      this.outputNode.connect(this.analyser)
    }
  }

  private startSampling(): void {
    this.connectAudio()
    const analyser = this.analyser
    if (!analyser || this.samplingFrame !== undefined) return
    const buffer = new Float32Array(analyser.frequencyBinCount)
    const sample = () => {
      this.samplingFrame = requestAnimationFrame(sample)
      if (analyser.context.state !== 'running') return
      analyser.getFloatTimeDomainData(buffer)
      this.events.sample({
        channels: [{ frames: Array.from(buffer) }],
        timestamp: this.element.currentTime,
      })
    }
    this.samplingFrame = requestAnimationFrame(sample)
  }

  private stopSampling(): void {
    if (this.samplingFrame !== undefined) cancelAnimationFrame(this.samplingFrame)
    this.samplingFrame = undefined
  }

  get loop(): boolean {
    this.assertUsable('loop')
    return this.element.loop
  }

  set loop(value: boolean) {
    this.assertUsable('loop')
    assertFlag(value, 'AudioPlayer.loop')
    this.element.loop = value
  }

  get muted(): boolean {
    this.assertUsable('muted')
    return this.element.muted
  }

  set muted(value: boolean) {
    this.assertUsable('muted')
    assertFlag(value, 'AudioPlayer.muted')
    this.element.muted = value
  }

  get pan(): number {
    return this.panValue
  }

  set pan(value: number) {
    this.assertUsable('pan')
    assertPan(value, 'AudioPlayer.pan')
    this.panValue = value
    if (this.panNode) this.panNode.pan.value = value
    else if (value !== 0 && (this.sourceNode || this.playing)) this.connectAudio()
  }

  get volume(): number {
    this.assertUsable('volume')
    return this.element.volume
  }

  set volume(value: number) {
    this.assertUsable('volume')
    assertVolume(value, 'AudioPlayer.volume')
    this.element.volume = value
  }

  get playbackRate(): number {
    this.assertUsable('playbackRate')
    return this.element.playbackRate
  }

  get shouldCorrectPitch(): boolean {
    this.assertUsable('shouldCorrectPitch')
    return this.element.preservesPitch
  }

  set shouldCorrectPitch(value: boolean) {
    this.assertUsable('shouldCorrectPitch')
    assertFlag(value, 'AudioPlayer.shouldCorrectPitch')
    this.element.preservesPitch = value
  }

  play(): void {
    this.assertUsable('play')
    this.finished = false
    this.connectAudio()
    if (audioContext) resumeAudioContext(audioContext)
    const element = this.element
    const started = element.play()
    if (started && typeof started.catch === 'function') {
      started.catch((error: unknown) => {
        if (
          this.element === element &&
          !this.removed &&
          !element.error &&
          (!(error instanceof DOMException) || error.name !== 'AbortError')
        ) {
          this.failure = error instanceof Error ? error.message : 'audio playback failed'
        }
      })
    }
  }

  pause(): void {
    this.assertUsable('pause')
    this.element.pause()
    this.stopSampling()
  }

  seekTo(
    seconds: number,
    toleranceMillisBefore?: number,
    toleranceMillisAfter?: number,
  ): Promise<void> {
    this.assertUsable('seekTo')
    assertSeconds(seconds, 'AudioPlayer.seekTo')
    if (toleranceMillisBefore !== undefined) {
      assertTolerance(toleranceMillisBefore, 'AudioPlayer.seekTo')
    }
    if (toleranceMillisAfter !== undefined) {
      assertTolerance(toleranceMillisAfter, 'AudioPlayer.seekTo')
    }
    this.finished = false
    this.element.currentTime = seconds
    if (!this.element.seeking) return Promise.resolve()
    return new Promise((resolve) => {
      this.element.addEventListener('seeked', () => resolve(), { once: true })
    })
  }

  replace(source: AudioSource): void {
    this.assertUsable('replace')
    const normalized = normalizeSource(source, 'AudioPlayer.replace')
    this.finished = false
    this.failure = null
    this.buffering = false
    this.stopSampling()
    // a Web Audio source cannot go back to direct output for a non-CORS source.
    if (this.sourceNode && !this.canSampleSource(normalized.uri)) {
      const previous = this.element
      this.clearElement()
      const element = new Audio()
      element.preload = previous.preload
      element.loop = previous.loop
      element.muted = previous.muted
      element.volume = previous.volume
      element.playbackRate = previous.playbackRate
      element.preservesPitch = previous.preservesPitch
      this.element = element
      this.elementListeners = new AbortController()
      this.observeElement()
      moveNowPlayingElement(this.playerId, element)
    }
    if (normalized.uri === undefined) {
      this.element.removeAttribute('src')
    } else {
      this.element.src = normalized.uri
    }
    this.element.load()
  }

  setNowPlayingInfo(info: AudioNowPlayingInfo): Promise<void> {
    this.assertUsable('setNowPlayingInfo')
    return claimNowPlaying(
      {
        key: this.playerId,
        getElement: () => this.element,
        play: async () => this.play(),
        pause: async () => this.pause(),
        seek: (positionMs) => this.seekTo(positionMs / 1000),
      },
      info,
      'AudioPlayer.setNowPlayingInfo',
      () => !this.removed,
    )
  }

  async clearNowPlayingInfo(): Promise<void> {
    releaseNowPlaying(this.playerId)
  }

  remove(): void {
    if (this.removed) return
    this.removed = true
    releaseNowPlaying(this.playerId)
    this.events.removeAll()
    this.clearElement()
  }

  private clearElement(): void {
    this.elementListeners.abort()
    this.stopSampling()
    this.outputNode?.disconnect()
    this.outputNode = undefined
    this.analyser = undefined
    this.sourceNode?.disconnect()
    this.sourceNode = undefined
    this.equalizerNodes = undefined
    this.panNode = undefined
    this.element.pause()
    this.element.removeAttribute('src')
    this.element.load()
  }

  getStatus(): AudioStatus {
    this.assertUsable('getStatus')
    return {
      currentTime: this.currentTime,
      didJustFinish: this.finished,
      duration: this.duration,
      error: this.failure,
      id: this.playerId,
      isBuffering: this.isBuffering,
      isLoaded: this.isLoaded,
      loop: this.loop,
      mute: this.muted,
      playbackRate: this.playbackRate,
      playing: this.playing,
      shouldCorrectPitch: this.shouldCorrectPitch,
    }
  }

  setPlaybackRate(rate: number, pitchCorrectionQuality?: PitchCorrectionQuality): void {
    this.assertUsable('setPlaybackRate')
    assertRate(rate, 'AudioPlayer.setPlaybackRate')
    if (pitchCorrectionQuality !== undefined) {
      assertPitchQuality(pitchCorrectionQuality, 'AudioPlayer.setPlaybackRate')
    }
    if (rate < 0 || rate > 2) throw rateError('AudioPlayer.setPlaybackRate')
    this.element.playbackRate = rate
  }

  addListener<Event extends keyof AudioEvents>(
    event: Event,
    listener: AudioEvents[Event],
  ): AudioPlayerSubscription
  addListener(...args: AudioListenerArgs): AudioPlayerSubscription {
    this.assertUsable('addListener')
    return this.events.add(...args)
  }

  removeAllListeners(): void {
    this.events.removeAll()
  }

  private assertUsable(verb: string): void {
    if (this.removed) throw new Error(`AudioPlayer.${verb}: the player was removed`)
  }
}

export function createPlayer(
  source: AudioSource = null,
  options: AudioPlayerOptions = {},
): AudioPlayer {
  const normalized = normalizeSource(source, 'Audio.createPlayer')
  const updateIntervalMs = resolveUpdateInterval(options, 'Audio.createPlayer')
  assertCrossOrigin(options.crossOrigin, 'Audio.createPlayer')
  const element = new Audio()
  element.preload = 'auto'
  if (options.crossOrigin !== undefined) element.crossOrigin = options.crossOrigin
  if (normalized.uri !== undefined) element.src = normalized.uri
  const id = `player-${AudioPlayerId.next++}`
  return new AudioPlayer(element, id, updateIntervalMs)
}

const AudioPlayerId = { next: 1 }
