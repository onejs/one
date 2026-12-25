import { realpathSync } from 'node:fs'
import { dirname, pathFunctions } from '@one/host-paths/path'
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

type ResolveProfile = {
  esm: boolean
  conditionNames: string[]
  extensions: string[]
  mainFields: string[]
  aliasFields: string[]
  exports: boolean
  extensionAliases: { suffix: string; replacements: string[] }[]
  moduleRoots: string[] | undefined
  aliases: { name: string; target: string }[]
  workspaceSource: boolean
  typeDeclarations: boolean
}

type ResolverHost = {
  platform: NodeJS.Platform
  resolveSync: (specifier: string, directory: string, profile: ResolveProfile) => string
}

const bunHost: ResolverHost = {
  platform: process.platform,
  resolveSync: (...request) => Reflect.apply(Bun.resolveSync, Bun, request),
}

let verifiedProfile = false

// Bun takes and answers host paths; a resolver's callers name modules by their module path
export function createModuleResolver(
  { workspaceSource = false } = {},
  host: ResolverHost = bunHost,
) {
  const { hostPath, moduleId } = pathFunctions(host.platform)
  function configure(options: ModuleResolveOptions) {
    const {
      conditionNames = [],
      extensions = ['.js', '.json', '.node'],
      mainFields = ['main'],
    } = options
    const profile: ResolveProfile = {
      esm: !conditionNames.includes('require'),
      conditionNames,
      extensions,
      mainFields,
      aliasFields: options.aliasFields ?? [],
      exports: options.exportsFields?.includes('exports') ?? true,
      extensionAliases: Object.entries(options.extensionAlias ?? {}).map(
        ([suffix, replacements]) => ({ suffix, replacements }),
      ),
      moduleRoots: options.modules?.map(hostPath),
      aliases: Object.entries(options.alias ?? {}).map(([name, target]) => ({
        name,
        target: hostPath(target),
      })),
      workspaceSource,
      typeDeclarations: extensions.includes('.d.ts'),
    }
    return (importer: string, specifier: string) => {
      try {
        const path = host.resolveSync(
          hostPath(specifier),
          hostPath(dirname(importer)),
          profile,
        )
        return path ? { path: moduleId(path) } : { ignored: true }
      } catch (error) {
        return { error: error instanceof Error ? error.message : String(error) }
      }
    }
  }

  if (host === bunHost && !verifiedProfile) {
    const executable = moduleId(realpathSync(bunExecutable))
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
