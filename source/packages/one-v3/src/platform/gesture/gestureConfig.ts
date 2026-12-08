import { PeachError, PeachStatus } from '@one/runtime/globals/core-status'
import {
  RecognizerKind,
  RecognizerFlag,
  PanField,
  TapField,
  LongPressField,
  FlingField,
  Toggle,
} from './codes'
import type { ArenaConfig, RecognizerDesc } from './gestureContract'

// the core's readRecognizer: an unset field is NaN, the personality's default
export function readArenaConfig(desc: RecognizerDesc): ArenaConfig {
  const flags = desc.flags ?? 0
  const tap = desc.tap ?? {}
  const press = desc.longPress ?? {}
  const pan = desc.pan ?? {}
  const fling = desc.fling ?? {}
  const tapSet = tap.set ?? 0
  const pressSet = press.set ?? 0
  const panSet = pan.set ?? 0
  const flingSet = fling.set ?? 0
  const field = (set: number, bit: number, value = 0) => (set & bit ? value : NaN)
  const range = (bit: number, value: readonly [number, number] = [0, 0]) =>
    panSet & bit ? value : ([NaN, NaN] as const)
  const config: ArenaConfig = {
    kind: desc.kind,
    enabled: !(flags & 1),
    outside: !!(flags & 2),
    slop:
      flags & 4
        ? [
            desc.hitSlop?.left ?? 0,
            desc.hitSlop?.top ?? 0,
            desc.hitSlop?.right ?? 0,
            desc.hitSlop?.bottom ?? 0,
            desc.hitSlop?.width ?? 0,
            desc.hitSlop?.height ?? 0,
          ]
        : null,
    taps: field(tapSet, TapField.taps, tap.taps),
    maxDuration: field(tapSet, TapField.maxDurationMs, tap.maxDurationMs),
    maxDelay: field(tapSet, TapField.maxDelayMs, tap.maxDelayMs),
    maxDist: field(tapSet, TapField.maxDist, tap.maxDist),
    maxDx: field(tapSet, TapField.maxDeltaX, tap.maxDeltaX),
    maxDy: field(tapSet, TapField.maxDeltaY, tap.maxDeltaY),
    minPointers:
      desc.kind === RecognizerKind.pan
        ? field(panSet, PanField.minPointers, pan.minPointers)
        : field(tapSet, TapField.minPointers, tap.minPointers),
    manual: !!(flags & RecognizerFlag.manualActivation),
    averageTouches: !!(flags & RecognizerFlag.avgTouches),
    maxPointers: field(panSet, PanField.maxPointers, pan.maxPointers),
    minDist: field(panSet, PanField.minDist, pan.minDist),
    minVelocity: field(panSet, PanField.minVelocity, pan.minVelocity),
    minVelocityX: field(panSet, PanField.minVelocityX, pan.minVelocityX),
    minVelocityY: field(panSet, PanField.minVelocityY, pan.minVelocityY),
    activeX: range(PanField.activeOffsetX, pan.activeOffsetX),
    activeY: range(PanField.activeOffsetY, pan.activeOffsetY),
    failX: range(PanField.failOffsetX, pan.failOffsetX),
    failY: range(PanField.failOffsetY, pan.failOffsetY),
    afterLongPress: field(
      panSet,
      PanField.activateAfterLongPressMs,
      pan.activateAfterLongPressMs,
    ),
    minDuration: field(pressSet, LongPressField.minDurationMs, press.minDurationMs),
    pressDist: field(pressSet, LongPressField.maxDist, press.maxDist),
    pointers:
      desc.kind === RecognizerKind.fling
        ? field(flingSet, FlingField.pointers, fling.pointers)
        : field(pressSet, LongPressField.pointers, press.pointers),
    direction: field(flingSet, FlingField.direction, fling.direction),
    activateOnStart: !!(flags & RecognizerFlag.activateOnStart),
    staysWhenOutside: !!(flags & RecognizerFlag.staysWhenOutside),
    uiControl: !!(flags & RecognizerFlag.uiControl),
    cancelsTouches: desc.cancelsTouchesInView !== Toggle.off,
    disallowInterruption: !!(flags & RecognizerFlag.disallowInterruption),
    yieldsToContinuous: !!(flags & RecognizerFlag.yieldsToContinuous),
    wheel: !!(flags & RecognizerFlag.wheel),
    wheelSmoothingMs: 0,
    simultaneousWithScroll: !!(flags & RecognizerFlag.simultaneousWithScroll),
    requireToFail: [],
    simultaneousWith: [],
    blocks: [],
    groups: [],
  }
  const distance = (value: number) =>
    Number.isNaN(value) || (value >= 0 && value < Infinity)
  const toggles = [
    desc.cancelsTouchesInView,
    desc.delaysTouchesBegan,
    desc.delaysTouchesEnded,
  ]
  if (
    !(desc.kind >= RecognizerKind.tap && desc.kind <= RecognizerKind.nativeView) ||
    flags & ~8191 ||
    !toggles.every((toggle) => toggle === undefined || (toggle >= 0 && toggle <= 2)) ||
    config.slop?.some((value) => Math.abs(value) === Infinity) ||
    tapSet & ~127 ||
    config.taps < 1 ||
    config.minPointers < 1 ||
    (tapSet & TapField.minPointers && (tap.minPointers ?? 0) < 1) ||
    ![
      config.maxDuration,
      config.maxDelay,
      config.maxDist,
      config.maxDx,
      config.maxDy,
    ].every(distance) ||
    pressSet & ~7 ||
    config.pointers < 1 ||
    flingSet & ~3 ||
    (flingSet & FlingField.pointers && (fling.pointers ?? 0) < 1) ||
    (flingSet & FlingField.direction &&
      !((fling.direction ?? 0) >= 1 && (fling.direction ?? 0) <= 15)) ||
    !distance(config.minDuration) ||
    !distance(config.pressDist) ||
    panSet & ~2047 ||
    (panSet & PanField.minPointers && (pan.minPointers ?? 0) < 1) ||
    config.maxPointers < 1 ||
    (
      [
        [PanField.minDist, pan.minDist],
        [PanField.minVelocity, pan.minVelocity],
        [PanField.minVelocityX, pan.minVelocityX],
        [PanField.minVelocityY, pan.minVelocityY],
        [PanField.activateAfterLongPressMs, pan.activateAfterLongPressMs],
      ] as const
    ).some(([bit, value]) => panSet & bit && !Number.isFinite(value ?? 0)) ||
    [config.activeX, config.activeY, config.failX, config.failY].some(
      (offsets, index) =>
        panSet & (PanField.activeOffsetX << index) && offsets.some(Number.isNaN),
    )
  )
    throw new PeachError(PeachStatus.invalid, 'invalid recognizer')
  return config
}
