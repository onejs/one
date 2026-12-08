import { realpathSync } from 'node:fs'
import { dirname } from 'node:path'
import { bunExecutable } from './bunProcess'

export type ModuleResolveOptions = {
  conditionNames?: string[]
  extensions?: string[]
  mainFields?: string[]
  aliasFields?: string[]
  exportsFields?: string[]
  extensionAlias?: Record<string, string[]>
  modules?: string[]
  alias?: Record<string, string>
}

let verifiedProfile = false

export function createModuleResolver({ workspaceSource = false } = {}) {
  function configure(options: ModuleResolveOptions) {
    const {
      conditionNames = [],
      extensions = ['.js', '.json', '.node'],
      mainFields = ['main'],
    } = options
    const profile = {
      esm: !conditionNames.includes('require'),
      conditionNames,
      extensions,
      mainFields,
      aliasFields: options.aliasFields ?? [],
      exports: options.exportsFields?.includes('exports') ?? true,
      extensionAliases: Object.entries(options.extensionAlias ?? {}).map(
        ([suffix, replacements]) => ({ suffix, replacements }),
      ),
      moduleRoots: options.modules,
      aliases: Object.entries(options.alias ?? {}).map(([name, target]) => ({
        name,
        target,
      })),
      workspaceSource,
      typeDeclarations: extensions.includes('.d.ts'),
    }
    return (importer: string, specifier: string) => {
      try {
        const path: string = Reflect.apply(Bun.resolveSync, Bun, [
          specifier,
          dirname(importer),
          profile,
        ])
        return path ? { path } : { ignored: true }
      } catch (error) {
        return { error: error instanceof Error ? error.message : String(error) }
      }
    }
  }

  if (!verifiedProfile) {
    const executable = realpathSync(bunExecutable)
    const specifier = '@one/resolve-profile-probe'
    const probe = configure({ alias: { [specifier]: executable } })
    if (probe(executable, specifier).path !== executable)
      throw new Error(
        'One’s resolver requires the pinned Bun. Use enterOneBun or the installed One CLI.',
      )
    verifiedProfile = true
  }
  return configure
}
