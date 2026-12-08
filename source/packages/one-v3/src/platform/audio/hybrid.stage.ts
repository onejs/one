import type { OneAudio } from '../specs/OneAudio.nitro'

export function audioNative(): OneAudio {
  throw new Error('Audio: Stage audio requires runStage')
}

export function withAudioNative<T>(run: (driver: OneAudio) => Promise<T>): Promise<T> {
  return run(audioNative())
}
