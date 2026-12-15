import type { createBunPlugin } from './bun'
type Builder = Parameters<ReturnType<typeof createBunPlugin>['plugin']['setup']>[0]
export type Input = Parameters<Parameters<Builder['onResolve']>[1]>[0]
export type Result = { load?: Bun.OnLoadResultSourceCode; resolve?: Bun.OnResolveResult }
export type Query = { id: number; hook: number; input: Input; key: string }
export type Output = Pick<Bun.BuildArtifact, 'kind' | 'path'>
export type Cache = Map<string, Map<string, Result>>
export type Start = {
  options: Bun.BuildConfig
  hooks: { load: boolean; filter: Bun.PluginConstraints }[]
  cache: Cache
}

type Answer = { id: number; result: Result; error?: string }
export type Done = { outputs: Output[]; unused: string[] }

export async function linkDevSsr() {
  const { options, hooks, cache } = await new Promise<Start>((resolve) =>
    process.once('message', (start: Start) => resolve(start)),
  )
  const unused = new Set(cache.keys())
  let sequence = 0
  const pending = new Map<number, PromiseWithResolvers<Result>>()
  process.on('message', ({ id, result, error }: Answer) => {
    const call = pending.get(id)!
    pending.delete(id)
    if (error) call.reject(new Error(error))
    else call.resolve(result)
  })
  function request(hook: number, input: Input) {
    unused.delete(input.importer)
    const key = hook + '\0' + input.kind + '\0' + input.path
    const hit = cache.get(input.importer)?.get(key)
    if (hit) return hit
    const id = sequence++
    const call = Promise.withResolvers<Result>()
    pending.set(id, call)
    process.send!({ id, hook, input, key } satisfies Query)
    return call.promise
  }
  const result = await Bun.build({
    ...options,
    plugins: [
      {
        name: 'one-compiler',
        setup(builder) {
          hooks.forEach(({ filter, load }, index) => {
            if (load)
              builder.onLoad(
                filter,
                async ({ path }) => (await request(index, { path, importer: path })).load,
              )
            else
              builder.onResolve(
                filter,
                async ({ path, importer, kind }) =>
                  (await request(index, { path, importer, kind })).resolve,
              )
          })
        },
      },
    ],
  })
  const outputs = result.outputs.map(({ path, kind }) => ({ path, kind }))
  await new Promise<void>((resolve, reject) =>
    process.send!(
      { outputs, unused: [...unused] } satisfies Done,
      (error: Error | null) => (error ? reject(error) : resolve()),
    ),
  )
}
