// the split recipe owns the delivery names and the source of each artifact.
import {
  canvasKitWorldWasm,
  worldWasmArtifacts,
} from '../core-abi/world/wasmArtifacts.ts'

export const variants = ['graphite', 'headless'] satisfies string[]
export function productionArtifacts(backend: string): [string, string][] {
  return [
    ['canvaskit.js', backend === 'headless' ? 'canvaskit-headless.js' : 'canvaskit.js'],
    [
      'canvaskit.wasm',
      backend === 'headless' ? 'canvaskit-headless.wasm' : 'canvaskit.wasm',
    ],
    ['skottie.wasm', `canvaskit-${backend}-skottie.wasm`],
    ['gif/gif.wasm', `canvaskit-${backend}-gif.wasm`],
    ['rive/rive.wasm', `canvaskit-${backend}-rive.wasm`],
    ['usd/usd.wasm', `canvaskit-${backend}-usd.wasm`],
    ['pdf/pdf.wasm', `canvaskit-${backend}-pdf.wasm`],
    ...(backend === 'headless'
      ? []
      : worldWasmArtifacts.map(([, , file]): [string, string] => [
          file,
          canvasKitWorldWasm(backend, file),
        ])),
    ['dict.dat', 'canvaskit-text-data.bin'],
    ['source.json', 'source.json'],
  ]
}
export const recipePins = {
  objectsRecipeSha256: 'canvaskit-compile-inputs.ts',
  siteSeedRecipeSha256: 'native-artifacts.ts',
  skottieRecipeSha256: 'canvaskit-skottie-build.ts',
  gifRecipeSha256: 'canvaskit-gif.ts',
  usdRecipeSha256: 'canvaskit-usd.ts',
  nativeSideRecipeSha256: 'canvaskit-native-side.ts',
  upstreamRecipeSha256: 'canvaskit-upstream.ts',
  worldRecipeSha256: 'canvaskit-world-build.ts',
  textDataRecipeSha256: 'canvaskit-text-data.ts',
  hiddenSymbolsRecipeSha256: 'hidden-symbols.ts',
  exposeStackRecipeSha256: 'expose-stack.ts',
  buildUtilsRecipeSha256: 'canvaskit-build-utils.ts',
  servicesRecipeSha256: 'canvaskit-services-build.ts',
  embedRecipeSha256: 'canvaskit-embed-build.ts',
  wireRecipeSha256: 'canvaskit-wire-build.ts',
  serviceModuleRecipeSha256: 'canvaskit-service-module.ts',
  webViewRecipeSha256: 'canvaskit-webview-build.ts',
  buildContractRecipeSha256: 'canvaskit-build-contract.ts',
  aotContractRecipeSha256: 'canvaskit-aot-contract.ts',
  webgpuPortRecipeSha256: 'canvaskit-webgpu-port.ts',
}
