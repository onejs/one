import { pathFunctions } from '@one/host-paths/path'

type Loaded = Bun.OnLoadResultSourceCode | undefined

export interface ModuleBuilder {
  onLoad(
    constraints: Bun.PluginConstraints,
    load: (args: { path: string }) => Loaded | Promise<Loaded>,
  ): void
  onResolve(
    constraints: Bun.PluginConstraints,
    resolve: (args: {
      path: string
      importer: string
      kind?: string
    }) => Bun.OnResolveResult | undefined,
  ): void
}

// Bun names a file as its host does and tests a filter on that name; a plugin set up through
// this builder reads and answers module paths
export function modulePathBuilder(
  builder: ModuleBuilder,
  platform: NodeJS.Platform = process.platform,
): ModuleBuilder {
  if (platform !== 'win32') return builder
  const { hostPath, moduleId } = pathFunctions(platform)
  return {
    onLoad({ filter, namespace = 'file' }, load) {
      const namesFolder = namespace === 'file' && filter.source.includes('/')
      builder.onLoad({ filter: namesFolder ? /.*/ : filter, namespace }, (args) => {
        const path = moduleId(args.path)
        if (!namesFolder || filter.test(path)) return load({ ...args, path })
      })
    },
    onResolve(constraints, resolve) {
      builder.onResolve(constraints, (args) => {
        const result = resolve({
          ...args,
          path: moduleId(args.path),
          importer: moduleId(args.importer),
        })
        return result?.path && !result.external
          ? { ...result, path: hostPath(result.path) }
          : result
      })
    },
  }
}
