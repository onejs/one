import { existsSync, readFileSync } from 'node:fs'
import { builtinModules } from 'node:module'
import { frameworkFile, frameworkModule } from './frameworkFiles'
import { dirname, isAbsolute, join, resolve } from './hostPaths'
import { resolvePath } from './resolvePath'
import type { OneProjectOptions } from './projectOptions'
import type { CompilerPlugin } from './types'

const safeAreaPackage = 'react-native-safe-area-context'
const safeAreaWeb = frameworkModule('packages/one-v3/src/router/safeAreaWeb')
const gameSource = frameworkFile('packages/one-v3/src/game') + '/'

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value)
}

export function absorbedSafeAreaAliases(
  root: string,
  platform: 'web' | 'native',
): Record<string, string> {
  const packageFile = join(root, 'package.json')
  const app: unknown = existsSync(packageFile)
    ? JSON.parse(readFileSync(packageFile, 'utf8'))
    : {}
  if (!isRecord(app)) throw new Error(`invalid package manifest: ${packageFile}`)
  const declaresSafeArea = [app.dependencies, app.devDependencies].some(
    (packages) => isRecord(packages) && Object.hasOwn(packages, safeAreaPackage),
  )
  if (declaresSafeArea) return {}
  return {
    [safeAreaPackage]:
      platform === 'web'
        ? safeAreaWeb
        : frameworkModule('packages/one-v3/src/router/safeAreaNative.native'),
  }
}

export function environmentAliases(
  root: string,
  aliases?: OneProjectOptions['alias'],
): CompilerPlugin {
  root = resolve(root)
  const absorbed: Partial<Record<'web' | 'native', Record<string, string>>> = {}
  const resolved = new Map<string, string>()
  return {
    name: 'one:environment-aliases',
    resolve(specifier, importer, environment) {
      const isWeb = environment.platform === 'web'
      const platform = isWeb ? 'web' : 'native'
      const general = aliases?.[platform]
      const specific = isWeb
        ? environment.consumer === 'client'
          ? aliases?.client
          : aliases?.ssr
        : aliases?.[environment.platform]
      const configured =
        specific && Object.hasOwn(specific, specifier)
          ? specific[specifier]
          : general && Object.hasOwn(general, specifier)
            ? general[specifier]
            : undefined
      const isGameTypegpu =
        importer.startsWith(gameSource) && /^typegpu(?:\/|$)/.test(specifier)
      const target =
        configured ??
        (isGameTypegpu ? specifier : undefined) ??
        (specifier === safeAreaPackage
          ? (absorbed[platform] ??= absorbedSafeAreaAliases(root, platform))[specifier]
          : undefined)
      if (!target) return
      let path = resolved.get(target)
      if (!path) {
        let cache = true
        if (isAbsolute(target)) path = target
        else {
          try {
            path = resolvePath(target, root)
          } catch (error) {
            if (!isAbsolute(importer)) {
              if (isGameTypegpu)
                throw new Error(
                  'one/game requires the optional peer dependency "typegpu". Install it with: bun add typegpu',
                )
              throw error
            }
            try {
              path = resolvePath(target, dirname(importer))
            } catch (nested) {
              if (isGameTypegpu)
                throw new Error(
                  'one/game requires the optional peer dependency "typegpu". Install it with: bun add typegpu',
                )
              throw nested
            }
            cache = false
          }
        }
        if (cache) resolved.set(target, path)
      }
      if (builtinModules.includes(path) || path.startsWith('node:'))
        return { kind: 'file', path, external: true }
      return { kind: 'file', path }
    },
  }
}
