import { flushSyncWork, type PeachRoot } from '../../web/react-client'
import { publishKeyboardEvent } from './native-core'

type FrameEventDispatch = PeachRoot['dispatch']

declare global {
  function __peachCall(
    op: 'setFrameEventDispatch',
    dispatch: FrameEventDispatch,
    keyboard: typeof publishKeyboardEvent,
    flush: typeof flushSyncWork,
  ): Uint8Array | undefined
}

export function setFrameEventDispatch(
  root: Pick<PeachRoot, 'dispatch' | 'shareUrgentWork'>,
  call = __peachCall,
) {
  const state = call(
    'setFrameEventDispatch',
    root.dispatch,
    publishKeyboardEvent,
    flushSyncWork,
  )
  if (state) root.shareUrgentWork?.(state)
}
