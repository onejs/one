import { rethrowNativeError } from '../nativeError'
import { readEqualizer } from './equalizer'
import { createPlayerEvents } from './events'
import { audioNative } from './hybrid'
import { stagePlayerDriver, type PlayerDriver } from './playerDriver'
import { nativeAudioUri } from './source'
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
  resolveUpdateInterval,
} from './validate'
import type { OneAudio } from '../specs/OneAudio.nitro'
import type {
  AudioNowPlayingInfo,
  AudioPlayerStatus,
  PitchCorrectionQuality,
} from './contracts'
import type {
  AudioEqualizer,
  AudioEvents,
  AudioListenerArgs,
  AudioSample,
  AudioPlayer as AudioPlayerShape,
  AudioPlayerOptions,
  AudioPlayerSubscription,
  AudioSource,
  AudioStatus,
} from './types'

export type * from './types'

function sync<T>(work: () => T): T {
  try {
    return work()
  } catch (error) {
    return rethrowNativeError(error)
  }
}

type NativeSampling = Pick<OneAudio, 'readPlayerAudioSample' | 'setPlayerSamplingEnabled'>

function hasNativeSampling(
  driver: PlayerDriver,
): driver is PlayerDriver & NativeSampling {
  return (
    'readPlayerAudioSample' in driver &&
    typeof driver.readPlayerAudioSample === 'function' &&
    'setPlayerSamplingEnabled' in driver &&
    typeof driver.setPlayerSamplingEnabled === 'function'
  )
}

function pollNativeSamples(
  native: NativeSampling,
  id: string,
  emit: (sample: AudioSample) => void,
): () => void {
  sync(() => native.setPlayerSamplingEnabled(id, true))
  let frame = requestAnimationFrame(function read() {
    frame = requestAnimationFrame(read)
    const sample = sync(() => native.readPlayerAudioSample(id))
    if (sample) emit(sample)
  })
  return () => {
    cancelAnimationFrame(frame)
    sync(() => native.setPlayerSamplingEnabled(id, false))
  }
}

export class AudioPlayer implements AudioPlayerShape {
  private playerId: string
  private removed = false
  private stopSamples: (() => void) | undefined
  private panValue = 0
  private events: ReturnType<typeof createPlayerEvents>

  // obtain through Audio.createPlayer().
  constructor(
    id: string,
    updateIntervalMs: number,
    private driver: PlayerDriver = audioNative(),
  ) {
    this.playerId = id
    this.events = createPlayerEvents(() => this.getStatus(), updateIntervalMs)
  }

  get id(): string {
    return this.playerId
  }

  get currentTime(): number {
    return this.status().currentTime
  }

  get duration(): number {
    return this.status().duration
  }

  get playing(): boolean {
    return this.status().playing
  }

  get paused(): boolean {
    return this.status().paused
  }

  get isLoaded(): boolean {
    return this.status().isLoaded
  }

  get isBuffering(): boolean {
    return this.status().isBuffering
  }

  get isAudioSamplingSupported(): boolean {
    return (
      !this.removed &&
      (this.driver.supportsPlayerSampling?.(this.playerId) ??
        hasNativeSampling(this.driver))
    )
  }

  setAudioSamplingEnabled(enabled: boolean): void {
    assertFlag(enabled, 'AudioPlayer.setAudioSamplingEnabled')
    if (this.removed) return
    if (enabled && !this.stopSamples && this.isAudioSamplingSupported) {
      const emit = (sample: AudioSample) => this.events.sample(sample)
      const { driver, playerId } = this
      this.stopSamples = hasNativeSampling(driver)
        ? pollNativeSamples(driver, playerId, emit)
        : driver.listenToPlayerSamples?.(playerId, emit)
    } else if (!enabled) {
      this.stopSamples?.()
      this.stopSamples = undefined
    }
  }

  get loop(): boolean {
    return this.status().loop
  }

  set loop(value: boolean) {
    this.assertUsable('loop')
    assertFlag(value, 'AudioPlayer.loop')
    sync(() => this.driver.setPlayerLoop(this.playerId, value))
  }

  get muted(): boolean {
    return this.status().muted
  }

  set muted(value: boolean) {
    this.assertUsable('muted')
    assertFlag(value, 'AudioPlayer.muted')
    sync(() => this.driver.setPlayerMuted(this.playerId, value))
  }

  get pan(): number {
    return this.panValue
  }

  set pan(value: number) {
    this.assertUsable('pan')
    assertPan(value, 'AudioPlayer.pan')
    sync(() => this.driver.setPlayerPan(this.playerId, value))
    this.panValue = value
  }

  get volume(): number {
    return this.status().volume
  }

  set volume(value: number) {
    this.assertUsable('volume')
    assertVolume(value, 'AudioPlayer.volume')
    sync(() => this.driver.setPlayerVolume(this.playerId, value))
  }

  get playbackRate(): number {
    return this.status().playbackRate
  }

  get shouldCorrectPitch(): boolean {
    return this.status().shouldCorrectPitch
  }

  set shouldCorrectPitch(value: boolean) {
    this.assertUsable('shouldCorrectPitch')
    assertFlag(value, 'AudioPlayer.shouldCorrectPitch')
    sync(() => this.driver.setPlayerPitchCorrection(this.playerId, value))
  }

  play(): void {
    this.assertUsable('play')
    sync(() => this.driver.playerPlay(this.playerId))
  }

  pause(): void {
    this.assertUsable('pause')
    sync(() => this.driver.playerPause(this.playerId))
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
    return this.driver
      .playerSeek(this.playerId, seconds, toleranceMillisBefore, toleranceMillisAfter)
      .catch(rethrowNativeError)
  }

  replace(source: AudioSource): void {
    this.assertUsable('replace')
    const normalized = normalizeSource(source, 'AudioPlayer.replace')
    const uri = driverUri(this.driver, normalized.uri)
    sync(() => this.driver.playerReplace(this.playerId, uri, normalized.headers))
  }

  setNowPlayingInfo(info: AudioNowPlayingInfo): Promise<void> {
    this.assertUsable('setNowPlayingInfo')
    return this.driver
      .setPlayerNowPlayingInfo(this.playerId, info)
      .catch(rethrowNativeError)
  }

  // removal already released any claim, so clearing after it is a no-op.
  clearNowPlayingInfo(): Promise<void> {
    if (this.removed) return Promise.resolve()
    return this.driver.clearPlayerNowPlayingInfo(this.playerId).catch(rethrowNativeError)
  }

  remove(): void {
    if (this.removed) return
    this.setAudioSamplingEnabled(false)
    this.removed = true
    this.events.removeAll()
    sync(() => this.driver.removePlayer(this.playerId))
  }

  getStatus(): AudioStatus {
    const status = this.status()
    return {
      currentTime: status.currentTime,
      didJustFinish: status.didJustFinish,
      duration: status.duration,
      error: status.error ?? null,
      id: this.playerId,
      isBuffering: status.isBuffering,
      isLoaded: status.isLoaded,
      loop: status.loop,
      mute: status.muted,
      playbackRate: status.playbackRate,
      playing: status.playing,
      shouldCorrectPitch: status.shouldCorrectPitch,
    }
  }

  setPlaybackRate(rate: number, pitchCorrectionQuality?: PitchCorrectionQuality): void {
    this.assertUsable('setPlaybackRate')
    assertRate(rate, 'AudioPlayer.setPlaybackRate')
    if (pitchCorrectionQuality !== undefined) {
      assertPitchQuality(pitchCorrectionQuality, 'AudioPlayer.setPlaybackRate')
    }
    sync(() => this.driver.setPlayerRate(this.playerId, rate, pitchCorrectionQuality))
  }

  setEqualizer(settings: AudioEqualizer): void {
    this.assertUsable('setEqualizer')
    const { enabled, preamp, gains } = readEqualizer(settings)
    sync(() => this.driver.setPlayerEqualizer(this.playerId, enabled, preamp, gains))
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

  private status(): AudioPlayerStatus {
    this.assertUsable('status')
    return sync(() => this.driver.getPlayerStatus(this.playerId))
  }

  private assertUsable(verb: string): void {
    if (this.removed) throw new Error(`AudioPlayer.${verb}: the player was removed`)
  }
}

// the stage page's audio element resolves any url the worker can; a native
// player opens a path
function driverUri(driver: PlayerDriver, uri: string | undefined) {
  if (uri === undefined || driver === stagePlayerDriver) return uri
  return nativeAudioUri(uri)
}

export function createPlayer(
  source: AudioSource = null,
  options: AudioPlayerOptions = {},
): AudioPlayer {
  const normalized = normalizeSource(source, 'Audio.createPlayer')
  const updateIntervalMs = resolveUpdateInterval(options, 'Audio.createPlayer')
  assertCrossOrigin(options.crossOrigin, 'Audio.createPlayer')
  const driver = stagePlayerDriver ?? audioNative()
  const uri = driverUri(driver, normalized.uri)
  // nitro checks arity, so only the stage driver receives the options
  const id = sync(() =>
    stagePlayerDriver
      ? stagePlayerDriver.createPlayer(uri, normalized.headers, options)
      : driver.createPlayer(uri, normalized.headers),
  )
  return new AudioPlayer(id, updateIntervalMs, driver)
}
