import { createHash } from 'node:crypto'
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { readFile, readdir } from 'node:fs/promises'
import { removeRetryingSync } from '@one/bundler/host-files'
import { basename, dirname, extname, join, relative } from '@one/bundler/host-paths'
import { platformSuffixes } from '@one/route-manifest'
import { isReactNativeImageAsset } from './assets'
import { imageDimensions } from './imageDimensions'

function packagedType(path: string) {
  return (
    extname(path)
      .slice(1)
      .toLowerCase()
      .replace(/[^a-z0-9]/g, '') || 'bin'
  )
}

function assetName(path: string) {
  const extension = extname(path)
  const match =
    /^(.*?)(?:@(\d+(?:\.\d+)?)x)?(?:\.(ios|macos|android|windows|linux|desktop|native))?$/.exec(
      basename(path, extension),
    )!
  return {
    name: match[1],
    scale: Number(match[2] ?? 1),
    platform: match[3],
    type: extension.slice(1).toLowerCase(),
  }
}

export async function nativeAssetModule(
  path: string,
  root: string,
  platform: string,
  reactNative = true,
  nativeAssets?: Map<string, Uint8Array>,
) {
  const directory = dirname(path),
    requested = assetName(path)
  const suffixes = platformSuffixes(platform)
  const variants = new Map<number, { file: string; priority: number }>()
  for (const file of (await readdir(directory)).sort()) {
    const item = assetName(file)
    if (item.name !== requested.name || item.type !== requested.type) continue
    const priority = item.platform ? suffixes.indexOf(item.platform) : suffixes.length
    if (priority < 0) continue
    const previous = variants.get(item.scale)
    if (!previous || priority < previous.priority)
      variants.set(item.scale, { file: join(directory, file), priority })
  }
  const scales = [...variants.keys()].sort((a, b) => a - b)
  const files = scales.map((scale) => variants.get(scale)!.file)
  if (!files.length) throw new Error(`no native asset variants: ${path}`)
  const bytes = await Promise.all(files.map((file) => readFile(file)))
  const hash = createHash('md5')
  for (const content of bytes) hash.update(content)
  const digest = hash.digest('hex')
  const sources = bytes.map((content, index) => {
    const name = `${digest}@${scales[index]}x.${packagedType(path)}`
    if (!nativeAssets) return [name, content.toString('base64')]
    nativeAssets.set(name, content)
    return [name]
  })
  if (!reactNative || !isReactNativeImageAsset(path)) {
    if (sources.length === 1) {
      return {
        contents: `module.exports = globalThis.__peachCall('assetURL', ...${JSON.stringify(sources[0])});`,
        loader: 'js' as const,
        watchFiles: files,
      }
    }
    const scale =
      platform === 'ios'
        ? "globalThis.__peachCall('assetScale')"
        : "globalThis.__peachCall('deviceMetrics').screen.scale"
    return {
      contents: `const assets = ${JSON.stringify(sources)};
const scales = ${JSON.stringify(scales)};
const scale = ${scale};
const index = scales.findIndex(candidate => candidate >= scale);
const asset = assets[index === -1 ? assets.length - 1 : index];
module.exports = globalThis.__peachCall('assetURL', ...asset);`,
      loader: 'js',
      watchFiles: files,
    } satisfies { contents: string; loader: 'js'; watchFiles: string[] }
  }
  const size = await imageDimensions(bytes[0]!)
  if (!size) throw new Error(`Cannot read native image dimensions: ${files[0]}`)
  const asset = {
    __packager_asset: true,
    fileSystemLocation: directory,
    httpServerLocation: '/assets/' + relative(root, directory).replaceAll('..', '_'),
    name: requested.name,
    type: requested.type,
    scales,
    hash: digest,
    width: size.width / scales[0]!,
    height: size.height / scales[0]!,
  }
  return {
    contents: `const { AssetRegistry } = require('react-native/src/private/assets/AssetRegistry');
const { default: resolveAssetSource } = require('react-native/Libraries/Image/resolveAssetSource');
const asset = ${JSON.stringify(asset)};
const uris = ${JSON.stringify(sources)}.map(asset => globalThis.__peachCall('assetURL', ...asset));
resolveAssetSource.addCustomSourceTransformer(resolver => {
  if (resolver.asset !== asset) return null;
  const scale = resolveAssetSource.pickScale(asset.scales);
  return { __packager_asset: true, width: asset.width, height: asset.height, scale, uri: uris[asset.scales.indexOf(scale)] };
});
module.exports = AssetRegistry.registerAsset(asset);`,
    loader: 'js',
    watchFiles: files,
  } satisfies { contents: string; loader: 'js'; watchFiles: string[] }
}

// android maps a stylesheet's font from the package, which stores this extension uncompressed
export function nativeFontFile(file: string, assets: Map<string, Uint8Array>) {
  const bytes = readFileSync(file)
  const name = `${createHash('md5').update(bytes).digest('hex')}@1x.font`
  assets.set(name, bytes)
  return Buffer.from(`one-asset:${name}`)
}

export function writeNativeAssets(
  resources: string,
  assets: ReadonlyMap<string, Uint8Array> | undefined,
) {
  const directory = join(resources, 'one-native-assets')
  removeRetryingSync(directory, { recursive: true, force: true })
  if (!assets?.size) return
  mkdirSync(directory, { recursive: true })
  for (const [name, bytes] of assets) writeFileSync(join(directory, name), bytes)
}

// copies public/ into the app's native assets and returns each root path's asset name
export function nativePublicAssets(
  files: readonly { path: string; file: string }[],
  assets: Map<string, Uint8Array>,
) {
  const names: Record<string, string> = {}
  for (const { path, file } of files) {
    const bytes = readFileSync(file)
    const name = `${createHash('md5').update(bytes).digest('hex')}@1x.${packagedType(file)}`
    assets.set(name, bytes)
    names[path] = name
  }
  return names
}
