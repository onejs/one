import { join } from './hostPaths'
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
