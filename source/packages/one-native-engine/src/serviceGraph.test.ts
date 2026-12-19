import { expect, test } from 'bun:test'
import { join } from 'node:path'
import { sdkFacades } from '../../one-v3/native/apple/sdk/facades'
import { discoverOneSdkFrameworks } from './serviceGraph'

// the host writes the facade's folder with `\` on Windows and `/` elsewhere
test('a facade module names its SDK framework on every host', () => {
  expect(
    discoverOneSdkFrameworks([
      join(sdkFacades, 'UIKit.mjs'),
      join(sdkFacades, 'Foundation', 'index.mjs'),
    ]),
  ).toEqual(['Foundation', 'UIKit'])
})
