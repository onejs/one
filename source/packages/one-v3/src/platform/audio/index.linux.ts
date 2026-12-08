import { AudioPlayer, createPlayer } from './player.native'
import { Audio as unavailable } from './unavailable'

export const Audio = Object.freeze({ ...unavailable, AudioPlayer, createPlayer })
export type * from './types'
