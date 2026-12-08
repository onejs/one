import { containerListeners, type ContainerEvent } from '../../ios/container-events'
import { ContainerKind, ContainerRecord } from '../../ios/container-record'
import { nativeSheetRecord } from '../../ios/sheet-record'
import type { PeachCore, PeachNode } from '../../web/coreContract'

type Presentation = NonNullable<PeachCore['configurePresentation']>
type Dismissed = Parameters<Presentation>[3]
type DismissRequest = Parameters<Presentation>[4]

function listen(anchor: PeachNode, onDismiss: Dismissed, shouldDismiss: DismissRequest) {
  containerListeners.set(anchor, ({ event, payload }: ContainerEvent) => {
    const { isPresented, eventCount, revision } = payload
    if (event === 'shouldDismiss' && typeof revision === 'number')
      return shouldDismiss(revision)
    if (
      event === 'presentedChange' &&
      isPresented === false &&
      typeof eventCount === 'number' &&
      typeof revision === 'number'
    )
      onDismiss(eventCount, revision)
  })
}

export const configurePresentation: Presentation = (
  anchor,
  content,
  spec,
  onDismiss,
  shouldDismiss,
) => {
  if (!containerListeners.has(anchor)) __peachCall('safeAreaProvider', content.slot, 0, 0)
  listen(anchor, onDismiss, shouldDismiss)
  if (spec.kind === 'popover') {
    // popover_record.h
    __peachCall(
      'container',
      anchor,
      'popover',
      new ContainerRecord(ContainerKind.popover)
        .flag(spec.open)
        .number(spec.revision)
        .number(spec.acknowledged)
        .optionalNumber(spec.contentSize?.width)
        .optionalNumber(spec.contentSize?.height)
        .bytes(),
    )
    return
  }
  __peachCall(
    'container',
    anchor,
    'sheet',
    nativeSheetRecord({
      isPresented: spec.open,
      revision: spec.revision,
      acknowledgedEvent: spec.acknowledged,
      detents: [{ type: 'medium', value: 0 }],
      selectedDetentType: '',
      selectedDetentValue: 0,
      acknowledgedDetentEvent: 0,
      detentRevision: 0,
      interactiveDismissDisabled: false,
      presentationDragIndicator: 'automatic',
      presentationBackgroundInteraction: 'disabled',
      presentationBackgroundInteractionDetentType: 'large',
      presentationBackgroundInteractionDetentValue: 0,
      presentationContentInteraction: 'automatic',
      presentationSizing: 'automatic',
      presentation: 'sheet',
      colorScheme: '',
      measuredHeight: 0,
    }).bytes(),
  )
}

export const configureDesktopPresentation: Presentation = (
  anchor,
  content,
  spec,
  onDismiss,
  shouldDismiss,
) => {
  listen(anchor, onDismiss, shouldDismiss)
  __peachCall(
    'container',
    anchor,
    spec.kind,
    new ContainerRecord(ContainerKind.desktopPresentation)
      .number(content.node)
      .number(spec.source ?? 0)
      .flag(spec.kind === 'popover')
      .flag(false)
      .flag(spec.open)
      .number(spec.revision)
      .number(spec.acknowledged)
      .optionalNumber(spec.contentSize?.width)
      .optionalNumber(spec.contentSize?.height)
      .flag(spec.manual === true)
      .bytes(),
  )
}

export function clearDesktopPresentation(anchor: PeachNode) {
  containerListeners.delete(anchor)
  __peachCall('clearPresentation', anchor)
}

declare global {
  function __peachCall(op: 'clearPresentation', anchor: PeachNode): void
}
