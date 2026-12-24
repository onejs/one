import { ContainerKind, ContainerRecord } from '../ios/container-record'
import type { PeachRect } from '../web/coreContract'

const presentationKinds: readonly (
  | 'popover'
  | 'dialog'
  | 'materialCard'
  | 'materialAlert'
)[] = ['popover', 'dialog', 'materialCard', 'materialAlert']

export function presentationRecord(spec: {
  kind: (typeof presentationKinds)[number]
  open: boolean
  revision?: number
  acknowledged?: number
  manual?: boolean
  dismissOutside?: boolean
  contentRect?: PeachRect
  title?: string
  message?: string
  actions?: readonly { id: string; label: string; role?: string }[]
}) {
  const record = new ContainerRecord(ContainerKind.androidDOMPresentation)
    .choice(presentationKinds, spec.kind)
    .flag(spec.open)
    .number(spec.revision ?? 0)
    .number(spec.acknowledged ?? 0)
    .flag(spec.manual)
    .flag(spec.dismissOutside)
    .flag(spec.contentRect !== undefined)
  if (spec.contentRect) {
    const { x, y, width, height } = spec.contentRect
    record.number(x).number(y).number(width).number(height)
  }
  record
    .string(spec.title)
    .string(spec.message)
    .count(spec.actions?.length ?? 0)
  for (const action of spec.actions ?? [])
    record.string(action.id).string(action.label).string(action.role)
  return record
}

export function sheetRecord(spec: {
  open: boolean
  revision?: number
  modal?: boolean
  fraction?: number
  guarded?: boolean
  detents?: readonly number[]
  dragIndicator?: boolean
  contentHeight?: number
  initialDetent?: number
}) {
  const record = new ContainerRecord(ContainerKind.androidSheet)
    .flag(spec.open)
    .number(spec.revision ?? 0)
    .flag(spec.modal ?? true)
    .number(spec.fraction ?? 0.5)
    .flag(spec.guarded)
    .flag(spec.detents !== undefined)
  if (spec.detents) {
    record
      .flag(spec.dragIndicator)
      .optionalNumber(spec.contentHeight)
      .optionalNumber(spec.initialDetent)
      .count(spec.detents.length)
    for (const detent of spec.detents) record.number(detent)
  }
  return record
}
