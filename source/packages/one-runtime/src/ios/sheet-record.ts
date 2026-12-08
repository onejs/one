import { ContainerKind, ContainerRecord } from './container-record'

// the fields of a sheet record (native/core/containers/sheet_record.h), with
// its background color already processed
export type NativeSheetFields = {
  isPresented: boolean
  acknowledgedEvent: number
  revision: number
  detents: readonly { type: string; value: number }[]
  selectedDetentType: string
  selectedDetentValue: number
  acknowledgedDetentEvent: number
  detentRevision: number
  interactiveDismissDisabled: boolean
  presentationDragIndicator: string
  presentationBackground?: unknown
  presentationCornerRadius?: number
  presentationBackgroundInteraction: string
  presentationBackgroundInteractionDetentType: string
  presentationBackgroundInteractionDetentValue: number
  presentationContentInteraction: string
  presentationSizing: string
  presentation: string
  colorScheme: string
  measuredHeight: number
}

// native/core/containers/sheet_record.h reads these in this order
export function nativeSheetRecord(sheet: NativeSheetFields) {
  const out = new ContainerRecord(ContainerKind.nativeSheet)
    .flag(sheet.isPresented)
    .number(sheet.acknowledgedEvent)
    .number(sheet.revision)
    .count(sheet.detents.length)
  for (const detent of sheet.detents) out.string(detent.type).number(detent.value)
  return out
    .string(sheet.selectedDetentType)
    .number(sheet.selectedDetentValue)
    .number(sheet.acknowledgedDetentEvent)
    .number(sheet.detentRevision)
    .flag(sheet.interactiveDismissDisabled)
    .string(sheet.presentationDragIndicator)
    .color(sheet.presentationBackground)
    .optionalNumber(sheet.presentationCornerRadius)
    .string(sheet.presentationBackgroundInteraction)
    .string(sheet.presentationBackgroundInteractionDetentType)
    .number(sheet.presentationBackgroundInteractionDetentValue)
    .string(sheet.presentationContentInteraction)
    .string(sheet.presentationSizing)
    .string(sheet.presentation)
    .string(sheet.colorScheme)
    .number(sheet.measuredHeight)
}
