import { expect, test } from 'bun:test'
import { join } from '@one/host-paths/path'
import { sdkFacades } from '../../one-v3/native/apple/sdk/facades'
import { discoverOneSdkFrameworks } from './serviceGraph'

test('a facade module names its SDK framework on every host', () => {
  expect(
    discoverOneSdkFrameworks([
      join(sdkFacades, 'UIKit.mjs'),
      join(sdkFacades, 'Foundation', 'index.mjs'),
    ]),
  ).toEqual(['Foundation', 'UIKit'])
})
