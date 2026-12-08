import {
  codeOf,
  CompositionKind,
  Ellipsize,
  TextMetrics,
  PeachError,
  PeachStatus,
  RecognizerKind,
  ScrollFlag,
  Toggle,
  type ParagraphProps,
  type PeachPointerPoint,
  type RecognizerDesc,
  type ScrollProps,
} from '../../web/coreContract'
import { enumMembers, enumOrdinal } from '../style/schema'
import { readHandle, writeHandle } from './handle'
import type { Kernel } from '../../kernel/kernel'

const DESC_BYTES = 320
export const SCROLL_BYTES = 112
const KERNEL_BYTES = 16
const INSTRUCTION_BYTES = 24

export function recognizerRecord(desc: RecognizerDesc) {
  const relations = [
    desc.requireToFail ?? [],
    desc.simultaneousWith ?? [],
    desc.blocks ?? [],
  ]
  let size = DESC_BYTES + relations.reduce((sum, list) => sum + list.length * 8, 0)
  const allocate = (length: number, alignment: number) => {
    const offset = Math.ceil(size / alignment) * alignment
    size = offset + length
    return offset
  }
  const sourceGroups = desc.groups ?? []
  const groupOffset = allocate(sourceGroups.length * 12, 4)
  const groups = sourceGroups.map((group) => ({
    kind: group.kind,
    offset: allocate(group.members.length * 8, 4),
    members: group.members.map((handles) => ({
      handles,
      offset: allocate(handles.length * 8, 8),
    })),
  }))
  const record = new Uint8Array(size)
  const v = new DataView(record.buffer)
  const slop = desc.hitSlop
  const tap = desc.tap ?? {}
  const press = desc.longPress ?? {}
  const pan = desc.pan ?? {}
  const fling = desc.fling ?? {}
  v.setUint32(0, desc.kind, true)
  v.setUint32(4, desc.flags ?? 0, true)
  ;[slop?.left, slop?.top, slop?.right, slop?.bottom, slop?.width, slop?.height].forEach(
    (value, index) => v.setFloat64(8 + index * 8, value ?? NaN, true),
  )
  v.setUint32(56, desc.cancelsTouchesInView ?? 0, true)
  v.setUint32(60, desc.delaysTouchesBegan ?? 0, true)
  v.setUint32(64, desc.delaysTouchesEnded ?? 0, true)
  v.setUint32(72, tap.set ?? 0, true)
  v.setUint32(76, tap.taps ?? 0, true)
  v.setUint32(80, tap.minPointers ?? 0, true)
  ;[tap.maxDurationMs, tap.maxDelayMs, tap.maxDist, tap.maxDeltaX, tap.maxDeltaY].forEach(
    (value, index) => v.setFloat64(88 + index * 8, value ?? 0, true),
  )
  v.setUint32(128, press.set ?? 0, true)
  v.setUint32(132, press.pointers ?? 0, true)
  v.setFloat64(136, press.minDurationMs ?? 0, true)
  v.setFloat64(144, press.maxDist ?? 0, true)
  v.setUint32(176, pan.set ?? 0, true)
  v.setUint32(180, pan.minPointers ?? 0, true)
  v.setUint32(184, pan.maxPointers ?? 0, true)
  ;[
    pan.minDist,
    pan.minVelocity,
    pan.minVelocityX,
    pan.minVelocityY,
    ...(pan.activeOffsetX ?? [0, 0]),
    ...(pan.activeOffsetY ?? [0, 0]),
    ...(pan.failOffsetX ?? [0, 0]),
    ...(pan.failOffsetY ?? [0, 0]),
    pan.activateAfterLongPressMs,
  ].forEach((value, index) => v.setFloat64(192 + index * 8, value ?? 0, true))
  v.setUint32(296, fling.set ?? 0, true)
  v.setUint32(300, fling.pointers ?? 0, true)
  v.setUint32(304, fling.direction ?? 0, true)
  let at = DESC_BYTES
  relations.forEach((list, index) => {
    list.forEach((handle, item) =>
      writeHandle(v, at + item * 8, handle < 0 ? -handle : handle),
    )
    v.setUint32(152 + index * 8, list.length ? at : 0, true)
    v.setUint32(156 + index * 8, list.length, true)
    at += list.length * 8
  })
  v.setUint32(308, groups.length ? groupOffset : 0, true)
  v.setUint32(312, groups.length, true)
  v.setFloat32(316, desc.wheelSmoothingMs ?? 0, true)
  groups.forEach((group, index) => {
    const offset = groupOffset + index * 12
    v.setUint32(offset, group.kind, true)
    v.setUint32(offset + 4, group.members.length ? group.offset : 0, true)
    v.setUint32(offset + 8, group.members.length, true)
    group.members.forEach((branch, member) => {
      const offset = group.offset + member * 8
      v.setUint32(offset, branch.handles.length ? branch.offset : 0, true)
      v.setUint32(offset + 4, branch.handles.length, true)
      branch.handles.forEach((handle, item) =>
        writeHandle(v, branch.offset + item * 8, handle < 0 ? -handle : handle),
      )
    })
  })
  return record
}

export function readRecognizerRecord(
  record: Uint8Array,
  resolve: (handle: number) => number,
  readRelations = true,
): RecognizerDesc {
  const v = new DataView(record.buffer, record.byteOffset, record.byteLength)
  const u = (at: number) => v.getUint32(at, true)
  const f = (at: number) => v.getFloat64(at, true)
  const handles = (at: number, count: number) =>
    Array.from({ length: count }, (_, i) => resolve(readHandle(v, at + 8 * i)))
  const kind = codeOf(RecognizerKind, u(0))
  if (kind === undefined) throw new PeachError(PeachStatus.invalid, 'recognizer kind')
  return {
    kind,
    flags: u(4),
    hitSlop: {
      left: f(8),
      top: f(16),
      right: f(24),
      bottom: f(32),
      width: f(40),
      height: f(48),
    },
    cancelsTouchesInView: codeOf(Toggle, u(56)),
    delaysTouchesBegan: codeOf(Toggle, u(60)),
    delaysTouchesEnded: codeOf(Toggle, u(64)),
    tap: {
      set: u(72),
      taps: u(76),
      minPointers: u(80),
      maxDurationMs: f(88),
      maxDelayMs: f(96),
      maxDist: f(104),
      maxDeltaX: f(112),
      maxDeltaY: f(120),
    },
    longPress: { set: u(128), pointers: u(132), minDurationMs: f(136), maxDist: f(144) },
    pan: {
      set: u(176),
      minPointers: u(180),
      maxPointers: u(184),
      minDist: f(192),
      minVelocity: f(200),
      minVelocityX: f(208),
      minVelocityY: f(216),
      activeOffsetX: [f(224), f(232)],
      activeOffsetY: [f(240), f(248)],
      failOffsetX: [f(256), f(264)],
      failOffsetY: [f(272), f(280)],
      activateAfterLongPressMs: f(288),
    },
    fling: { set: u(296), pointers: u(300), direction: u(304) },
    ...(v.getFloat32(316, true) > 0 && { wheelSmoothingMs: v.getFloat32(316, true) }),
    ...(readRelations && {
      requireToFail: handles(u(152), u(156)),
      simultaneousWith: handles(u(160), u(164)),
      blocks: handles(u(168), u(172)),
      groups: Array.from({ length: u(312) }, (_, i) => {
        const at = u(308) + i * 12
        const kind = codeOf(CompositionKind, u(at))
        if (kind === undefined)
          throw new PeachError(PeachStatus.invalid, 'composition kind')
        return {
          kind,
          members: Array.from({ length: u(at + 8) }, (_, member) => {
            const branch = u(at + 4) + member * 8
            return handles(u(branch), u(branch + 4))
          }),
        }
      }),
    }),
  }
}

export function scrollRecord(props: ScrollProps) {
  const record = new Uint8Array(SCROLL_BYTES + props.snapOffsets.length * 8)
  const v = new DataView(record.buffer)
  v.setUint32(0, props.flags | (props.contentOffset ? ScrollFlag.contentOffset : 0), true)
  v.setUint32(4, props.alwaysBounce, true)
  v.setUint32(8, props.deceleration, true)
  v.setFloat64(16, props.decelerationRate, true)
  v.setFloat64(24, props.snapInterval, true)
  v.setUint32(32, props.snapAlignment, true)
  v.setUint32(36, props.snapOffsets.length ? SCROLL_BYTES : 0, true)
  v.setUint32(40, props.snapOffsets.length, true)
  v.setFloat64(48, props.adjustedInset?.top ?? 0, true)
  v.setFloat64(56, props.adjustedInset?.left ?? 0, true)
  v.setFloat64(64, props.adjustedInset?.bottom ?? 0, true)
  v.setFloat64(72, props.adjustedInset?.right ?? 0, true)
  v.setFloat64(80, props.contentOffset?.x ?? 0, true)
  v.setFloat64(88, props.contentOffset?.y ?? 0, true)
  v.setFloat64(96, props.refreshBaseTopInset, true)
  v.setFloat64(104, props.refreshProgressViewOffset, true)
  props.snapOffsets.forEach((value, i) => v.setFloat64(SCROLL_BYTES + 8 * i, value, true))
  return record
}

export function readScrollRecord(record: Uint8Array): ScrollProps {
  if (record.byteLength < SCROLL_BYTES)
    throw new PeachError(PeachStatus.invalid, 'scroll record')
  const v = new DataView(record.buffer, record.byteOffset, record.byteLength)
  const u = (at: number) => v.getUint32(at, true)
  const f = (at: number) => v.getFloat64(at, true)
  const alwaysBounce = u(4),
    deceleration = u(8),
    snapAlignment = u(32)
  const flags = u(0)
  const snapAt = u(36)
  const snapCount = u(40)
  const refreshBaseTopInset = f(96)
  const refreshProgressViewOffset = f(104)
  if (
    (alwaysBounce !== 0 && alwaysBounce !== 1 && alwaysBounce !== 2) ||
    (deceleration !== 0 &&
      deceleration !== 1 &&
      deceleration !== 2 &&
      deceleration !== 3) ||
    (snapAlignment !== 0 && snapAlignment !== 1 && snapAlignment !== 2) ||
    (snapCount &&
      (snapAt < SCROLL_BYTES || snapAt + snapCount * 8 > record.byteLength)) ||
    !Number.isFinite(refreshBaseTopInset) ||
    !Number.isFinite(refreshProgressViewOffset)
  )
    throw new PeachError(PeachStatus.invalid, 'scroll record')
  return {
    flags: flags & ~ScrollFlag.contentOffset,
    alwaysBounce,
    deceleration,
    snapAlignment,
    decelerationRate: f(16),
    snapInterval: f(24),
    snapOffsets: Array.from({ length: snapCount }, (_, i) => f(snapAt + i * 8)),
    ...(flags & ScrollFlag.contentOffset && { contentOffset: { x: f(80), y: f(88) } }),
    adjustedInset: { top: f(48), left: f(56), bottom: f(64), right: f(72) },
    refreshBaseTopInset,
    refreshProgressViewOffset,
  }
}

export function motionRecord({ code, pool }: Kernel, output: number) {
  if (
    output >>> 0 !== output ||
    !code.every(
      ([op, a, b, c]) =>
        (op | 0) === op && (a | 0) === a && (b | 0) === b && (c | 0) === c,
    )
  )
    throw new PeachError(PeachStatus.invalid, 'peach_closure_motion: an integer field')
  const numbers = KERNEL_BYTES + code.length * INSTRUCTION_BYTES
  const record = new Uint8Array(numbers + pool.length * 8)
  const data = new DataView(record.buffer)
  data.setUint32(0, KERNEL_BYTES, true)
  data.setUint32(4, code.length, true)
  data.setUint32(8, numbers, true)
  data.setUint32(12, pool.length, true)
  code.forEach(([op, a, b, c, imm], index) => {
    const at = KERNEL_BYTES + index * INSTRUCTION_BYTES
    data.setInt32(at, op, true)
    data.setInt32(at + 4, a, true)
    data.setInt32(at + 8, b, true)
    data.setInt32(at + 12, c, true)
    data.setFloat64(at + 16, imm, true)
  })
  pool.forEach((value, index) => data.setFloat64(numbers + index * 8, value, true))
  return record
}

export function paragraphRecord(props: ParagraphProps) {
  const bytes = new Uint8Array(48)
  const v = new DataView(bytes.buffer)
  v.setUint32(0, props.numberOfLines, true)
  v.setUint32(4, props.ellipsizeMode, true)
  v.setUint32(8, Number(props.adjustsFontSizeToFit), true)
  v.setFloat64(16, props.minimumFontScale, true)
  v.setUint32(24, enumMembers('textAlign').length, true)
  v.setUint32(28, enumOrdinal('writingDirection', 'auto'), true)
  v.setUint32(32, Number(props.includeFontPadding), true)
  v.setUint32(36, enumOrdinal('textAlignVertical', 'auto'), true)
  v.setUint32(40, props.metrics, true)
  v.setUint32(44, Number(props.selectable ?? false), true)
  return bytes
}

export function readParagraphRecord(bytes: Uint8Array): ParagraphProps {
  const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  const ellipsizeMode = codeOf(Ellipsize, v.getUint32(4, true))
  const metrics = codeOf(TextMetrics, v.getUint32(40, true))
  if (ellipsizeMode === undefined || metrics === undefined)
    throw new PeachError(PeachStatus.invalid, 'paragraph record')
  return {
    numberOfLines: v.getUint32(0, true),
    ellipsizeMode,
    adjustsFontSizeToFit: v.getUint32(8, true) !== 0,
    minimumFontScale: v.getFloat64(16, true),
    includeFontPadding: v.getUint32(32, true) !== 0,
    metrics,
    selectable: v.getUint32(44, true) !== 0,
  }
}

export function pointerId(value: number): number {
  if (!Number.isInteger(value) || value < 0 || value > 0xffff_ffff)
    throw new PeachError(PeachStatus.invalid, 'invalid pointer id')
  return value
}

export function pointerRecord(points: readonly PeachPointerPoint[]) {
  const bytes = new Uint8Array(points.length * 24)
  const view = new DataView(bytes.buffer)
  points.forEach((point, index) => {
    const at = index * 24
    view.setUint32(at, pointerId(point.pointer), true)
    view.setUint32(at + 4, point.stationary ? 1 : 0, true)
    view.setFloat64(at + 8, point.x, true)
    view.setFloat64(at + 16, point.y, true)
  })
  return bytes
}
