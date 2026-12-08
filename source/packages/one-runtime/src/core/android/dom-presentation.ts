import { presentationRecord } from '../../android/presentation-records'
import { containerListeners, sendNativeContainer } from '../../ios/container-events'
import type { PeachCore } from '../../web/coreContract'

export const configureAndroidPresentation: NonNullable<
  PeachCore['configurePresentation']
> = (anchor, _content, spec, dismiss) => {
  containerListeners.set(anchor, ({ event, payload }) => {
    const { eventCount, revision } = payload
    if (
      event === 'dismiss' &&
      typeof eventCount === 'number' &&
      typeof revision === 'number'
    )
      dismiss(eventCount, revision)
  })
  sendNativeContainer(anchor, 'androidDOMPresentation', presentationRecord(spec).bytes())
}
