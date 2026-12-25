import { statSync } from 'node:fs'
import { dirname, extname, resolve } from '@one/bundler/host-paths'
import { Visitor } from '@one/bundler/oxc'
import { urlAssetExtensions } from '@one/bundler/url-resource'
import type { NativeEngineOptions } from './engine'
import type { CompilerPlugin, LoadedModule } from '@one/bundler'

const nativeAssetPattern = new RegExp(
  `(?:${[...urlAssetExtensions, '.bin', '.wasm'].map((extension) => '\\' + extension).join('|')})(?:\\?url)?$`,
  'i',
)
const assetPluginName = 'one:native-assets'
const reactNativeImages = new Set([
  '.png',
  '.jpg',
  '.jpeg',
  '.gif',
  '.webp',
  '.avif',
  '.svg',
])

export function isReactNativeImageAsset(file: string) {
  return reactNativeImages.has(extname(file).toLowerCase())
}

export function hasNativeAssetPlugin(plugins: readonly CompilerPlugin[] | undefined) {
  return plugins?.some(({ name }) => name === assetPluginName) ?? false
}

export function nativeAssetPlugin(
  load: (
    file: string,
    urlOnly: boolean,
  ) => LoadedModule | Promise<LoadedModule> | undefined,
): CompilerPlugin {
  return {
    name: assetPluginName,
    load: {
      filter: nativeAssetPattern,
      // bun ships a file it has no loader for in the web build
      otherFiles: true,
      run(id, _environment, kind) {
        if (kind === 'virtual') return
        if (id.endsWith('?url')) return load(id.slice(0, -4), true)
        return load(id, false)
      },
    },
  }
}

export function servedNativeAssetPlugin(
  options: Pick<NativeEngineOptions, 'conditions' | 'plugins'>,
  load: (file: string) => LoadedModule,
) {
  const reactNativeAssets =
    !options.conditions?.includes('one-native') && hasNativeAssetPlugin(options.plugins)
  return nativeAssetPlugin((file, urlOnly) => {
    if (
      reactNativeAssets &&
      !urlOnly &&
      file.includes('/node_modules/') &&
      isReactNativeImageAsset(file)
    )
      return
    return load(file)
  })
}

export const nativeAssetUrls: CompilerPlugin = {
  name: 'one:native-asset-urls',
  syntax: {
    filter: /\.(?:[cm]?[jt]s|jsx|tsx)$/,
    run(source, id, _environment, kind, syntax, edit) {
      if (kind !== 'file' || !source.includes('import.meta.url')) return
      new Visitor({
        NewExpression(node) {
          const [path, base] = node.arguments
          if (
            node.callee.type !== 'Identifier' ||
            node.callee.name !== 'URL' ||
            node.arguments.length !== 2 ||
            path?.type !== 'Literal' ||
            typeof path.value !== 'string' ||
            !/^\.\.?\//.test(path.value) ||
            base?.type !== 'MemberExpression' ||
            base.computed ||
            base.property.type !== 'Identifier' ||
            base.property.name !== 'url' ||
            base.object.type !== 'MetaProperty' ||
            base.object.meta.name !== 'import'
          )
            return
          const suffixAt = path.value.search(/[?#]/)
          const pathname = suffixAt < 0 ? path.value : path.value.slice(0, suffixAt)
          const suffix = suffixAt < 0 ? '' : path.value.slice(suffixAt)
          if (
            !nativeAssetPattern.test(pathname) ||
            !statSync(resolve(dirname(id), pathname), { throwIfNoEntry: false })?.isFile()
          )
            return
          const uri = `new URL(require(${JSON.stringify(pathname + '?url')}), globalThis.location?.href ?? globalThis.__oneNativeHost?.bundleURL ?? globalThis.__peachCall?.('bundleURL'))`
          if (!suffix) {
            edit().overwrite(node.start, node.end, uri)
            return
          }
          const tail = new URL(suffix, 'file:///')
          edit().overwrite(
            node.start,
            node.end,
            `((url) => {
  for (const [key, value] of new URLSearchParams(${JSON.stringify(tail.search)})) url.searchParams.append(key, value);
  url.hash = ${JSON.stringify(tail.hash)};
  return url;
})(${uri})`,
          )
        },
      }).visit(syntax().program)
    },
  },
}
