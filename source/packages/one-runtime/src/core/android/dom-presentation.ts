import { presentationRecord } from '../../android/presentation-records'
import {
  containerListeners,
  releaseNativeContainer,
  type sendNativeContainer,
} from '../../ios/container-events'
import type { NativeControlHost } from '../../web/coreContract'

// a DOM popover or modal dialog in a window of its own, the record sent however the host takes
// native containers
export function androidPresentation(send: typeof sendNativeContainer) {
  return {
    presentationContentSlot: false,
    clearPresentation: releaseNativeContainer,
    configurePresentation(anchor, _content, spec, dismiss) {
      containerListeners.set(anchor, ({ event, payload }) => {
        const { eventCount, revision } = payload
        if (
          event === 'dismiss' &&
          typeof eventCount === 'number' &&
          typeof revision === 'number'
        )
          dismiss(eventCount, revision)
      })
      send(anchor, 'androidDOMPresentation', presentationRecord(spec).bytes())
    },
  } satisfies NativeControlHost
}
