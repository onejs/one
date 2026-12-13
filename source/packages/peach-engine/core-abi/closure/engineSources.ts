import { existsSync, readdirSync, statSync } from 'node:fs'
import { join, relative } from 'node:path'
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
      const local = relative(native, path)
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
