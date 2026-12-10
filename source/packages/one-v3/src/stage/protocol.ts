import type { PointerPhase } from '../platform/gesture/gestureContract'
import type { SkinSound } from '../skin/types'
import type { StageAudioEvent, StageAudioRequest } from './audioProtocol'
import type { PeachHostKey, PeachRect } from '@one/runtime/web/coreContract'
import type {
  compositionEvents,
  DOMTextSelection,
  DOMTextState,
  textEditTypes,
} from '@one/runtime/web/text-contract'

export type StageSize = { width: number; height: number; scale: number }

export type StageTextEvent =
  | {
      type: 'text-edit'
      state: DOMTextState
      kind: (typeof textEditTypes)[number]
      data: string | null
    }
  | { type: 'text-selection'; selection: DOMTextSelection }
  | { type: 'text-composition'; phase: (typeof compositionEvents)[number]; data: string }
  | { type: 'text-focus'; focused: boolean }

export type ToStage =
  | ({
      type: 'start'
      canvas: OffscreenCanvas
      supportsAudioSampling: boolean
      reducedMotion: boolean
    } & StageSize)
  | StageAudioEvent
  | ({ type: 'resize' } & StageSize)
  | { type: 'reduced-motion'; enabled: boolean }
  | {
      type: 'pointer'
      phase: PointerPhase
      pointer: number
      x: number
      y: number
      time: number
    }
  | { type: 'hover'; exit: boolean; pointer: number; x: number; y: number; time: number }
  | { type: 'wheel'; x: number; y: number; dx: number; dy: number; time: number }
  | { type: 'key'; key: PeachHostKey; hostText: boolean }
  | (StageTextEvent & { node: number; revision: number })
  // a screen reader activated the mirror of this node
  | { type: 'activate'; node: number }
  | { type: 'hit-test'; id: number; node: number; x: number; y: number }
  // the page's own data for the app, from StageHandle.post
  | { type: 'app'; data: unknown }
  // what the page's picker chose for a pick-files request, null when dismissed
  | { type: 'picked-files'; id: number; files: File[] | null }

// one node of the stage's accessibility tree, mirrored into the page's DOM
export type StageAccessible = {
  node: number
  parent?: number
  // role and aria attributes
  attributes: Record<string, string>
  text?: string
  editor?: { tag: 'input' | 'textarea'; state: DOMTextState }
  activate: boolean
  // in stage points
  rect: PeachRect
}

export type FromStage =
  | { type: 'ready' }
  | { type: 'error'; message: string }
  | { type: 'accessibility'; nodes: StageAccessible[]; revision: number }
  | { type: 'focus'; node: number | null; revision: number }
  | { type: 'hit-test'; id: number; hit: boolean }
  | { type: 'text-state'; node: number; state: DOMTextState; revision: number }
  | StageAudioRequest
  | { type: 'skin-sound'; sound: SkinSound }
  // an <input type="file"> in the stage was activated
  | { type: 'pick-files'; id: number; accept: string[]; multiple: boolean }
