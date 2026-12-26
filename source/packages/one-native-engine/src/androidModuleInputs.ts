import { existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import {
  discoverAndroidModules,
  type AndroidModuleInputs,
} from '@one/bundler/android-modules'
import { dirname, join } from '@one/bundler/host-paths'

export { discoverAndroidModules, type AndroidModuleInputs }

export const androidModulesPlanFile = 'android-modules.json'

export function writeAndroidModulesPlan(
  inputsDir: string,
  plan: AndroidModuleInputs | undefined,
) {
  const file = join(inputsDir, androidModulesPlanFile)
  if (!plan) {
    rmSync(file, { force: true })
    return
  }
  mkdirSync(dirname(file), { recursive: true })
  writeFileSync(file, JSON.stringify(plan, null, 2) + '\n')
}

function stringArray(value: unknown, field: string, file: string): string[] {
  if (
    !Array.isArray(value) ||
    !value.every((entry): entry is string => typeof entry === 'string')
  )
    throw new Error(`${file}: expected string array at ${field}`)
  return value
}

export function readAndroidModulesPlan(
  inputsDir: string,
): AndroidModuleInputs | undefined {
  const file = join(inputsDir, androidModulesPlanFile)
  if (!existsSync(file)) return undefined
  const raw: unknown = JSON.parse(readFileSync(file, 'utf8'))
  if (!raw || typeof raw !== 'object' || Array.isArray(raw))
    throw new Error(`${file}: expected a JSON object`)
  return {
    sources: stringArray(Reflect.get(raw, 'sources'), 'sources', file),
    imported: stringArray(Reflect.get(raw, 'imported'), 'imported', file),
    maven: stringArray(Reflect.get(raw, 'maven'), 'maven', file),
    archives: stringArray(Reflect.get(raw, 'archives'), 'archives', file),
  }
}
