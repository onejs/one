import type { AudioListenerArgs, AudioSample, AudioStatus } from './types'

// status fan-out shared by the native and web players. expo emits status
// updates from native on an interval; here each player reads its own status
// on the same interval and emits to its listeners.

type StatusReader = () => AudioStatus

export function createPlayerEvents(read: StatusReader, updateIntervalMs: number) {
  const listeners = new Set<(status: AudioStatus) => void>()
  const sampleListeners = new Set<(sample: AudioSample) => void>()
  let timer: ReturnType<typeof setInterval> | null = null

  function emit(): void {
    const status = read()
    listeners.forEach((listener) => listener(status))
  }

  function stop(): void {
    if (timer !== null) {
      clearInterval(timer)
      timer = null
    }
  }

  return {
    sample(sample: AudioSample): void {
      sampleListeners.forEach((listener) => listener(sample))
    },
    add(...[event, listener]: AudioListenerArgs): { remove: () => void } {
      if (typeof listener !== 'function') {
        throw new Error('AudioPlayer.addListener: expected a listener function')
      }
      if (event === 'audioSampleUpdate') {
        sampleListeners.add(listener)
        return { remove: () => void sampleListeners.delete(listener) }
      }
      if (event !== 'playbackStatusUpdate') {
        throw new Error('AudioPlayer.addListener: expected a player event')
      }
      listeners.add(listener)
      if (timer === null) timer = setInterval(emit, updateIntervalMs)
      queueMicrotask(() => {
        if (listeners.has(listener)) listener(read())
      })
      return {
        remove: () => {
          listeners.delete(listener)
          if (listeners.size === 0) stop()
        },
      }
    },
    removeAll(): void {
      listeners.clear()
      sampleListeners.clear()
      stop()
    },
  }
}
