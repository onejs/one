import { rethrowNativeError } from '../nativeError'
import { isAndroid, isIOS } from '../serviceDriver.native'
import { storeReviewNative } from './backend'
import { StoreReview as unavailableStoreReview } from './unavailable'

function requestReview(): Promise<void> {
  if (!isIOS() && !isAndroid()) throw new Error('StoreReview requires a native build')
  return storeReviewNative().requestReview().catch(rethrowNativeError)
}

const nativeStoreReview = Object.freeze({ requestReview })

// iOS reviews through StoreKit and Android through Play In-App Review; other
// platforms keep the unavailable contract
export const StoreReview: typeof nativeStoreReview =
  isIOS() || isAndroid() ? nativeStoreReview : unavailableStoreReview
