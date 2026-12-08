import { ContainerKind, ContainerRecord } from '../ios/container-record'

export function nativeControlColor(value: unknown) {
  return typeof value === 'number' && Number.isFinite(value) ? value : undefined
}

export function progressBarRecord({
  animating,
  color,
  indeterminate,
  progress,
  styleAttr,
}: {
  animating?: boolean
  color: unknown
  indeterminate?: boolean
  progress?: number
  styleAttr?: string
}) {
  return new ContainerRecord(ContainerKind.androidProgressBar)
    .string(styleAttr)
    .flag(indeterminate ?? true)
    .number(progress ?? 0)
    .flag(animating ?? true)
    .color(nativeControlColor(color))
}

export function keyboardGestureRecord(
  show: boolean,
  dismiss: boolean,
  followsFinger: boolean,
  boxNone: boolean,
  offset: number,
) {
  return new ContainerRecord(ContainerKind.androidKeyboardGestureArea)
    .flag(show)
    .flag(dismiss)
    .flag(followsFinger)
    .flag(boxNone)
    .number(offset)
}
