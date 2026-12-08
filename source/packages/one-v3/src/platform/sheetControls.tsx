import { createContext, useContext } from 'react'
import { useControlled } from './controlled'
import { assertSwiftUIValue } from './generated/swiftui'
import type {
  FullScreenCoverProps,
  PresentationDetent,
  SheetProps,
} from './generated/sheetTypes'
import type { NativeSheetContent, NativeSheetProps } from '@one/runtime/ios/native-sheet'
import type { ComponentPropsWithoutRef, ComponentType } from 'react'

const DEFAULT_DETENTS = ['large'] as const
// internal adapter appearance; Swift.Sheet keeps its existing public contract.
export const SheetAppearanceContext = createContext<'light' | 'dark' | undefined>(
  undefined,
)
type NativeDetent = { type: string; value: number }
export type SheetHost = {
  Root: ComponentType<Omit<NativeSheetProps, 'ref'>>
  Content: ComponentType<ComponentPropsWithoutRef<typeof NativeSheetContent>>
  version(): number
}

function nativeDetent(detent: PresentationDetent): NativeDetent {
  if (detent === 'medium' || detent === 'large') return { type: detent, value: 0 }
  if (typeof detent !== 'object' || detent === null || Object.keys(detent).length !== 1)
    throw new Error('Invalid presentation detent')
  if (
    'fraction' in detent &&
    Number.isFinite(detent.fraction) &&
    detent.fraction > 0 &&
    detent.fraction <= 1
  )
    return { type: 'fraction', value: detent.fraction }
  if ('height' in detent && Number.isFinite(detent.height) && detent.height > 0)
    return { type: 'height', value: detent.height }
  throw new Error(
    'Presentation detent must be medium, large, a fraction in (0, 1], or a positive height',
  )
}

function publicDetent({ type, value }: NativeDetent): PresentationDetent {
  if (type === 'medium' || type === 'large') return type
  if (type === 'fraction') return { fraction: value }
  if (type === 'height') return { height: value }
  throw new Error(`Unknown native presentation detent: ${type}`)
}

function sameDetent(a: NativeDetent, b: NativeDetent) {
  return a.type === b.type && a.value === b.value
}

export function Sheet({
  host,
  isPresented,
  onIsPresentedChange,
  onDismiss,
  revision = 0,
  fitToContents = false,
  presentationDetents,
  selectedDetent,
  onSelectedDetentChange,
  detentRevision = 0,
  presentationDragIndicator = 'automatic',
  interactiveDismissDisabled = false,
  presentationBackground,
  presentationCornerRadius,
  presentationBackgroundInteraction = 'automatic',
  presentationContentInteraction = 'automatic',
  presentationSizing = 'automatic',
  children,
  style,
  ...props
}: SheetProps & { host: SheetHost }) {
  const colorScheme = useContext(SheetAppearanceContext)
  if (typeof isPresented !== 'boolean')
    throw new Error('Swift.Sheet isPresented must be a boolean')
  if (
    fitToContents &&
    (presentationDetents !== undefined ||
      selectedDetent !== undefined ||
      presentationSizing !== 'automatic' ||
      typeof presentationBackgroundInteraction === 'object')
  )
    throw new Error(
      'Swift.Sheet fitToContents requires automatic sizing and no explicit detents',
    )
  const requestedDetents = presentationDetents ?? DEFAULT_DETENTS
  if (!Array.isArray(requestedDetents) || !requestedDetents.length)
    throw new Error('Swift.Sheet requires at least one presentation detent')
  const detents = requestedDetents.map(nativeDetent)
  if (
    new Set(detents.map(({ type, value }) => `${type}:${value}`)).size !== detents.length
  )
    throw new Error('Swift.Sheet presentation detents must be unique')
  if ((selectedDetent === undefined) !== (onSelectedDetentChange === undefined))
    throw new Error(
      'Swift.Sheet selectedDetent and onSelectedDetentChange must be provided together',
    )
  const nativeSelection = selectedDetent ? nativeDetent(selectedDetent) : null
  if (nativeSelection && !detents.some((detent) => sameDetent(detent, nativeSelection)))
    throw new Error('Swift.Sheet selectedDetent must be in presentationDetents')
  const backgroundInteraction = (() => {
    if (typeof presentationBackgroundInteraction === 'string') {
      if (
        !['automatic', 'enabled', 'disabled'].includes(presentationBackgroundInteraction)
      )
        throw new Error('Invalid Swift.Sheet presentationBackgroundInteraction')
      return {
        mode: presentationBackgroundInteraction,
        detent: { type: 'large', value: 0 },
      }
    }
    if (
      typeof presentationBackgroundInteraction !== 'object' ||
      presentationBackgroundInteraction === null ||
      !('enabledUpThrough' in presentationBackgroundInteraction)
    )
      throw new Error('Invalid Swift.Sheet presentationBackgroundInteraction')
    const detent = nativeDetent(presentationBackgroundInteraction.enabledUpThrough)
    if (!detents.some((candidate) => sameDetent(candidate, detent)))
      throw new Error(
        'Swift.Sheet presentationBackgroundInteraction detent must be in presentationDetents',
      )
    return { mode: 'enabledUpThrough', detent }
  })()
  if (!['automatic', 'fitted', 'form', 'page'].includes(presentationSizing))
    throw new Error('Invalid Swift.Sheet presentationSizing')
  if (
    presentationCornerRadius !== undefined &&
    !(Number.isFinite(presentationCornerRadius) && presentationCornerRadius >= 0)
  )
    throw new Error(
      'Swift.Sheet presentationCornerRadius must be a finite nonnegative number',
    )
  const osVersion = host.version()
  assertSwiftUIValue(
    'iOS.Sheet.presentationDragIndicator',
    'Visibility',
    presentationDragIndicator,
    osVersion,
  )
  assertSwiftUIValue(
    'iOS.Sheet.presentationContentInteraction',
    'PresentationContentInteraction',
    presentationContentInteraction,
    osVersion,
  )
  const controlled = useControlled<{
    isPresented: boolean
    eventCount: number
    revision: number
  }>((event) => onIsPresentedChange(event.isPresented), revision)
  const controlledDetent = useControlled<{
    type: string
    value: number
    eventCount: number
    revision: number
  }>((event) => onSelectedDetentChange?.(publicDetent(event)), detentRevision)
  return (
    <host.Root
      {...props}
      style={[{ position: 'absolute', width: 0, height: 0 }, style]}
      isPresented={isPresented}
      revision={revision}
      acknowledgedEvent={controlled.acknowledgedEvent}
      detents={
        presentationDetents !== undefined || nativeSelection ? detents : COVER_DETENTS
      }
      selectedDetentType={nativeSelection?.type ?? ''}
      selectedDetentValue={nativeSelection?.value ?? 0}
      acknowledgedDetentEvent={controlledDetent.acknowledgedEvent}
      detentRevision={detentRevision}
      interactiveDismissDisabled={interactiveDismissDisabled}
      presentationDragIndicator={presentationDragIndicator}
      presentationBackground={presentationBackground}
      presentationCornerRadius={presentationCornerRadius}
      presentationBackgroundInteraction={backgroundInteraction.mode}
      presentationBackgroundInteractionDetentType={backgroundInteraction.detent.type}
      presentationBackgroundInteractionDetentValue={backgroundInteraction.detent.value}
      presentationContentInteraction={presentationContentInteraction}
      presentationSizing={fitToContents ? 'fitToContents' : presentationSizing}
      presentation="sheet"
      colorScheme={colorScheme ?? ''}
      onNativeSheetIsPresentedChange={({ nativeEvent }) =>
        controlled.onNativeChange(nativeEvent)
      }
      onNativeSheetDismiss={({ nativeEvent }) => {
        if (nativeEvent.revision === revision) onDismiss?.()
      }}
      onNativeSheetDetentChange={({ nativeEvent }) =>
        controlledDetent.onNativeChange(nativeEvent)
      }
    >
      <host.Content collapsable={false} style={{ position: 'absolute', left: 0, top: 0 }}>
        {children}
      </host.Content>
    </host.Root>
  )
}

// a cover reads no detents and no drag indicator; the native root applies neither on this
// presentation, so these carry the shape the spec requires and nothing more.
const COVER_DETENTS = [] as const
export function FullScreenCover({
  host,
  isPresented,
  onIsPresentedChange,
  onDismiss,
  revision = 0,
  children,
  style,
  ...props
}: FullScreenCoverProps & { host: SheetHost }) {
  if (typeof isPresented !== 'boolean')
    throw new Error('Swift.FullScreenCover isPresented must be a boolean')
  const controlled = useControlled<{
    isPresented: boolean
    eventCount: number
    revision: number
  }>((event) => onIsPresentedChange(event.isPresented), revision)
  return (
    <host.Root
      {...props}
      style={[{ position: 'absolute', width: 0, height: 0 }, style]}
      isPresented={isPresented}
      revision={revision}
      acknowledgedEvent={controlled.acknowledgedEvent}
      detents={COVER_DETENTS}
      selectedDetentType=""
      selectedDetentValue={0}
      acknowledgedDetentEvent={0}
      detentRevision={0}
      presentationBackgroundInteraction="automatic"
      presentationBackgroundInteractionDetentType="large"
      presentationBackgroundInteractionDetentValue={0}
      presentationContentInteraction="automatic"
      presentationSizing="automatic"
      interactiveDismissDisabled={false}
      presentationDragIndicator="automatic"
      presentation="fullScreenCover"
      colorScheme=""
      onNativeSheetIsPresentedChange={({ nativeEvent }) =>
        controlled.onNativeChange(nativeEvent)
      }
      onNativeSheetDismiss={({ nativeEvent }) => {
        if (nativeEvent.revision === revision) onDismiss?.()
      }}
    >
      <host.Content collapsable={false} style={{ position: 'absolute', left: 0, top: 0 }}>
        {children}
      </host.Content>
    </host.Root>
  )
}
