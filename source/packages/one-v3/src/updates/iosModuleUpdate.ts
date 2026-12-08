import { createModuleLoader } from '@one/native-engine/module-loader'
import type { ModuleDefinition } from '@one/native-engine/types'

type StartModules = (modules: ModuleDefinition[], entry: string) => unknown
interface ModuleSource {
  // compiled modules the source imports, in the order the app evaluates them
  imports: [string, ModuleDefinition['format']][]
  load: (start: StartModules) => unknown
}

declare global {
  function __peachCall(op: 'moduleUpdate'): ModuleSource | undefined
  function __peachCall(op: 'moduleUpdateFailed' | 'reloadApp'): void
}

// runs the app compiled, or with the selected update's changed modules as source
// bound to the compiled rest of the app
export async function loadIOSModuleUpdate(
  embedded: Record<string, () => Promise<unknown>>,
  loadCompiled: () => Promise<unknown>,
) {
  const update = __peachCall('moduleUpdate')
  if (!update) return loadCompiled()
  try {
    const bindings: ModuleDefinition[] = []
    for (const [id, format] of update.imports) {
      if (!Object.hasOwn(embedded, id))
        throw new Error(`the installed app does not contain ${id}`)
      const exports = await embedded[id]()
      bindings.push({
        id,
        format,
        dependencies: {},
        factory(module) {
          module.exports = exports
        },
      })
    }
    // a module the app imports later, such as a screen, can fail after launch;
    // the restarted app runs the previous update or the compiled app
    const failed = () => {
      __peachCall('moduleUpdateFailed')
      __peachCall('reloadApp')
    }
    return update.load((definitions, entry) =>
      createModuleLoader(null, undefined, failed).start(
        [...definitions, ...bindings],
        entry,
      ),
    )
  } catch (error) {
    __peachCall('moduleUpdateFailed')
    console.error('One module update could not load', error)
    return loadCompiled()
  }
}
