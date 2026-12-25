import { posix } from 'node:path'

export const ONE_BROWSER_KERNELS_RECEIPT = '.vite/one-browser-kernels.json'

export const oneBrowserKernelPaths = [
  {
    name: 'gestures',
    module: 'src/platform/gestures.web.ts',
    request: './web/gestures.wasm',
  },
  {
    name: 'list-policy',
    module: 'src/platform/web/listWindow.ts',
    request: './list-policy.wasm',
  },
  {
    name: 'world',
    module: 'src/game/scene/worldBrowser.ts',
    request: './world.wasm',
  },
  {
    name: 'world-animation',
    module: 'src/game/scene/worldBrowser.ts',
    request: './world-animation.wasm',
  },
  {
    name: 'world-effects',
    module: 'src/game/scene/worldBrowser.ts',
    request: './world-effects.wasm',
  },
  {
    name: 'world-particles',
    module: 'src/game/scene/worldBrowser.ts',
    request: './world-particles.wasm',
  },
  {
    name: 'world-environment',
    module: 'src/game/scene/worldBrowser.ts',
    request: './world-environment.wasm',
  },
  {
    name: 'world-lighting',
    module: 'src/game/scene/worldBrowser.ts',
    request: './world-lighting.wasm',
  },
  {
    name: 'physics',
    module: 'src/game/physics/backend.ts',
    request: './physics.wasm',
  },
  {
    name: 'ktx2',
    module: 'src/game/scene/ktx2Transcoder.ts',
    request: './ktx2.wasm',
  },
].map((kernel) => ({
  ...kernel,
  asset: posix.join(posix.dirname(kernel.module), kernel.request),
}))
