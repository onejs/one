import {
  codeOf,
  NestedScrollInput,
  NestedScrollPhase,
  PeachError,
  PeachStatus,
  type NestedScrollEvent,
  type NestedScrollHandler,
  type NestedScrollRequest,
  type NestedScrollResult,
} from '../../web/coreContract'
import { readHandle, writeHandle } from './handle'

export const NESTED_EVENT_BYTES = 72
export const NESTED_RESULT_BYTES = 40

export function nestedRequest(request: NestedScrollRequest): Uint8Array {
  const bytes = new Uint8Array(NESTED_EVENT_BYTES)
  const view = new DataView(bytes.buffer)
  const input = request.inputType ?? NestedScrollInput.touch
  const axes = request.axes ?? 0
  if (
    codeOf(NestedScrollPhase, request.phase) === undefined ||
    codeOf(NestedScrollInput, input) === undefined ||
    !Number.isInteger(axes) ||
    axes < 0 ||
    axes > 3
  )
    throw new PeachError(PeachStatus.invalid, 'invalid nested scroll request')
  writeHandle(view, 0, request.target)
  view.setUint32(24, request.phase, true)
  view.setUint32(28, input, true)
  view.setUint32(32, axes, true)
  view.setUint32(36, request.flingConsumed ? 1 : 0, true)
  view.setFloat64(40, request.deltaX ?? 0, true)
  view.setFloat64(48, request.deltaY ?? 0, true)
  view.setFloat64(56, request.consumedX ?? 0, true)
  view.setFloat64(64, request.consumedY ?? 0, true)
  return bytes
}

export function nestedEvent(view: DataView, pointer: number): NestedScrollEvent {
  const phase = codeOf(NestedScrollPhase, view.getUint32(pointer + 24, true))
  const inputType = codeOf(NestedScrollInput, view.getUint32(pointer + 28, true))
  if (phase === undefined || inputType === undefined)
    throw new PeachError(PeachStatus.host, 'invalid nested scroll callback')
  return {
    target: readHandle(view, pointer),
    parent: readHandle(view, pointer + 8),
    child: readHandle(view, pointer + 16),
    phase,
    inputType,
    axes: view.getUint32(pointer + 32, true),
    flingConsumed: view.getUint32(pointer + 36, true) !== 0,
    deltaX: view.getFloat64(pointer + 40, true),
    deltaY: view.getFloat64(pointer + 48, true),
    consumedX: view.getFloat64(pointer + 56, true),
    consumedY: view.getFloat64(pointer + 64, true),
  }
}

export function nestedReply(
  view: DataView,
  pointer: number,
  reply: ReturnType<NestedScrollHandler>,
): void {
  view.setUint32(pointer, reply?.handled ? 1 : 0, true)
  view.setFloat64(pointer + 8, reply?.consumedX ?? 0, true)
  view.setFloat64(pointer + 16, reply?.consumedY ?? 0, true)
}

export function nestedResult(view: DataView, pointer: number): NestedScrollResult {
  return {
    handled: view.getUint32(pointer, true) !== 0,
    consumedX: view.getFloat64(pointer + 8, true),
    consumedY: view.getFloat64(pointer + 16, true),
    offsetX: view.getFloat64(pointer + 24, true),
    offsetY: view.getFloat64(pointer + 32, true),
  }
}
