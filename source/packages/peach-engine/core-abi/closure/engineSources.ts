import { existsSync, readdirSync, statSync } from 'node:fs'
import { join, relative } from 'node:path'
import { posixSeparators } from '@one/host-paths'
import {
  isGuestEngineNativeInput,
  isGuestEngineSource,
  isStandaloneWasmSource,
} from '../../../peach-globals/build/swift-guest-engine-inputs'

export { isGuestEngineNativeInput, isGuestEngineSource }

function walkSources(
  native: string,
  root: string,
  skipDir?: (local: string) => boolean,
): string[] {
  const sources: string[] = []
  const walk = (dir: string) => {
    for (const name of readdirSync(dir).sort()) {
      const path = join(dir, name)
      const local = posixSeparators(relative(native, path))
      if (statSync(path).isDirectory()) {
        if (!skipDir?.(local)) walk(path)
      } else if (/\.(cpp|cc)$/.test(name) && !isStandaloneWasmSource(local))
        sources.push(local)
    }
  }
  walk(root)
  return sources
}

const peachOnlyDirs = new Set(['controllers', 'peach', 'shell'])

// the simulator sources that call into rive-runtime and compile with its flags
export const riveClientSources = new Set([
  'peach/animation/rive_abi_side.cpp',
  'peach/animation/rive_host.cpp',
  'peach/animation/rive_skia.cpp',
])

// the simulator sources that call into LightUSD and compile with its flags
export const usdClientSources = new Set([
  'peach/usd/usd_abi_side.cpp',
  'peach/usd/usd_reader.cpp',
])

export function engineSources(native: string): string[] {
  return walkSources(
    native,
    native,
    (local) =>
      local === 'third_party' || local === 'core/markdown' || peachOnlyDirs.has(local),
  )
}

export function peachSimulatorSources(native: string): string[] {
  const sources: string[] = []
  for (const dir of peachOnlyDirs) {
    const full = join(native, dir)
    if (existsSync(full))
      sources.push(
        ...walkSources(native, full, (local) => local === 'peach/core/markdown'),
      )
  }
  return sources
}
