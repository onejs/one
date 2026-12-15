import { presentationRecord } from '../../android/presentation-records'
import { containerListeners, sendNativeContainer } from '../../ios/container-events'
import type { PeachCore, PeachNode } from '../../web/coreContract'

// a DOM popover or modal dialog in a window of its own, the record sent however the host takes
// native containers
export function androidPresentation(
  send: (anchor: PeachNode, record: Uint8Array) => void,
): NonNullable<PeachCore['configurePresentation']> {
  return (anchor, _content, spec, dismiss) => {
    containerListeners.set(anchor, ({ event, payload }) => {
      const { eventCount, revision } = payload
      if (
        event === 'dismiss' &&
        typeof eventCount === 'number' &&
        typeof revision === 'number'
      )
        dismiss(eventCount, revision)
    })
    send(anchor, presentationRecord(spec).bytes())
  }
}

export const configureAndroidPresentation = androidPresentation((anchor, record) =>
  sendNativeContainer(anchor, 'androidDOMPresentation', record),
)
