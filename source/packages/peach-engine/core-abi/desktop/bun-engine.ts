import { bunEngineRoot as resolveEngineRoot } from '../../../one-native-engine/src/bunEngine'

const linuxVersion = '0.2.2-canary.desktop.20261128.1'
const pins = {
  'linux/x64': {
    version: linuxVersion,
    digest: '55c0c685aa873eb534c77168e24c92f08f073e13e52c6fe4d314f3cd8d65920b',
  },
  'linux/arm64': {
    version: linuxVersion,
    digest: 'fa4c39a920cb5d5f83045fff7f3d2ee24402edfbdeeb887c0c99c98235bc9620',
  },
  'windows/x64': {
    version: '0.2.2-canary.desktop.20261127.1',
    digest: '3899d971506f6d189ec0e3ea7210a611d0e951d83ba1992b559a3ea9c7b3b22d',
  },
}
const relinkPins = {
  'linux/x64': {
    version: linuxVersion,
    digest: '4ab2c619ee7fb639a233e77249defa8b7bb6806cfc9af10d1a7e9c313a11d36c',
    relink: true,
  },
  'linux/arm64': {
    version: linuxVersion,
    digest: '5720636b51b7c33c1548d262221d01cc60c47917bd480f8ff32214a1197b4809',
    relink: true,
  },
}

export function bunEngineRoot(platform: keyof typeof pins) {
  return resolveEngineRoot(platform, pins[platform])
}

// the release's objects and response files, for a host that links Bun into itself
export function bunEngineRelinkRoot(platform: keyof typeof relinkPins) {
  return resolveEngineRoot(platform, relinkPins[platform])
}
