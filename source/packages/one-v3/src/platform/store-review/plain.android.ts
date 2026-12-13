import { callAndroidService } from '../androidService'

export const StoreReview = Object.freeze({
  requestReview: () => callAndroidService<void>('StoreReview', 'requestReview'),
})
