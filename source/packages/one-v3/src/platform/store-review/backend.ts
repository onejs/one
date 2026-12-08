import { createNativeService } from '../serviceDriver.native'
import type { OneStoreReview } from '../specs/OneStoreReview.nitro'

let hybrid: OneStoreReview | undefined

export function storeReviewNative(): OneStoreReview {
  hybrid ??= createNativeService<OneStoreReview>('OneStoreReview')
  return hybrid
}
