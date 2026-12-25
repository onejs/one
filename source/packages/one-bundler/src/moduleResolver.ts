import { pathToFileURL } from 'node:url'
import { join } from '@one/host-paths/path'
import { createModuleResolver } from './resolveModule'

export { createModuleResolver, type ModuleResolveOptions } from './resolveModule'

let projectModule: ReturnType<ReturnType<typeof createModuleResolver>> | undefined

export function findProjectModule(root: string, name: string) {
  projectModule ??= createModuleResolver()({
    conditionNames: ['bun', 'node', 'import', 'default'],
    extensions: ['.js', '.mjs', '.cjs', '.json', '.ts', '.mts', '.cts'],
    mainFields: ['main'],
  })
  return projectModule(join(root, 'package.json'), name).path
}

export async function importProjectModule(root: string, name: string) {
  const path = findProjectModule(root, name)
  if (!path) throw new Error(`Install ${name} in ${root} to use this build plugin`)
  const { default: entry } = await import(pathToFileURL(path).href)
  return entry?.__esModule && Object.hasOwn(entry, 'default') ? entry.default : entry
}
