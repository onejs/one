import { hostPath, isAbsolute, moduleId } from '@one/host-paths/path'
import { bunExecutable, bunEnvironment, isBunEmbedded } from './bunProcess'
import { frameworkModule } from './frameworkFiles'
import type { createBunPlugin } from './bun'
import type { Input, Result, Query, Start, Output, Cache, Done } from './devSsrLink'

// bun's native linker allocates per graph. give each build its own process,
// leaving plugin closures and the request context in the dev server.
export function createDevSsrBuild(host: ReturnType<typeof createBunPlugin>) {
  const hooks: Start['hooks'] = []
  const callbacks: ((args: Input) => Result | Promise<Result>)[] = []
  host.plugin.setup({
    onLoad(filter, load) {
      hooks.push({ filter, load: true })
      callbacks.push(async (args) => ({ load: await load(args) }))
    },
    onResolve(filter, resolve) {
      hooks.push({ filter, load: false })
      callbacks.push((args) => ({ resolve: resolve(args) }))
    },
  })
  let cache: Cache = new Map()
  return {
    invalidate(affected: ReadonlySet<string>) {
      cache = new Map(cache)
      // the cache holds each importer as Bun names it
      for (const path of affected) cache.delete(hostPath(path))
    },
    async build(options: Bun.BuildConfig) {
      const inputs = cache
      let outputs: Output[] | undefined
      const embedded = isBunEmbedded(Bun.main)
      const cmd = embedded
        ? [bunExecutable, 'one:dev-ssr']
        : [
            bunExecutable,
            frameworkModule('packages/one-bundler/src/bunProcess'),
            'one:dev-ssr',
          ]
      const child = Bun.spawn(cmd, {
        env: embedded ? process.env : bunEnvironment(),
        stderr: 'pipe',
        ipc: async (message: Query | Done, process) => {
          if ('outputs' in message) {
            for (const path of message.unused) {
              inputs.delete(path)
              host.forget(moduleId(path))
            }
            outputs = message.outputs
            return
          }
          const { id, hook, input, key } = message
          try {
            const result = await callbacks[hook](input)
            if (isAbsolute(input.importer)) {
              let entries = inputs.get(input.importer)
              if (!entries) inputs.set(input.importer, (entries = new Map()))
              entries.set(key, result)
            }
            process.send({ id, result })
          } catch (error) {
            process.send({ id, error: String(error) })
          }
        },
        windowsHide: true,
      })
      child.send({ options, hooks, cache: inputs } satisfies Start)
      const [code, errors] = await Promise.all([
        child.exited,
        new Response(child.stderr).text(),
      ])
      if (code !== 0 || !outputs)
        throw new Error(errors || `One server build exited ${code}`)
      return outputs
    },
  }
}
