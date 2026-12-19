import { composeSourceMaps } from './sourceMap'
import { transformTreeShakeClient } from './treeShakeServerExports'
import type { CompilerPlugin } from './types'
import { posixSeparators } from '@one/host-paths'

export function clientTreeShake(root: string, routerRoot = 'app'): CompilerPlugin {
  return {
    name: 'one:client-tree-shake',
    transform: {
      filter: /\.[jt]sx?$/,
      run(module, id, environment) {
        if (
          environment.consumer !== 'client' ||
          /(?:^|\/)node_modules(?:\/|$)/.test(posixSeparators(id)) ||
          typeof module.contents !== 'string'
        ) {
          return
        }
        return transformTreeShakeClient(module.contents, id, root, routerRoot).then(
          (result) => {
            if (!result) return
            const map = result.map.toString()
            return {
              ...module,
              contents: result.code,
              map: composeSourceMaps(map, module.map),
            }
          },
        )
      },
    },
  }
}
