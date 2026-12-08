import { Crypto } from '../crypto/index.plain.ios'
import type { fontsNative as Sdk } from './backend.sdk'

let backend: ReturnType<typeof Sdk> | undefined

export const fontsNative = (): ReturnType<typeof Sdk> =>
  (backend ??= require('./backend.sdk').fontsNative(
    Crypto.digestString,
    (name: string) => {
      __peachCall('fontRegistered', name)
    },
  ))
