import { Crypto } from '../crypto/index.native'
import type { fontsNative as Sdk } from './backend.sdk'

let backend: ReturnType<typeof Sdk> | undefined

// the sdk backend evaluates its framework bindings on load, so it loads on first use
export const fontsNative = (): ReturnType<typeof Sdk> =>
  (backend ??= require('./backend.sdk').fontsNative(Crypto.digestString))
