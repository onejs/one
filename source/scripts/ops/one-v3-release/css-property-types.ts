import { cssPropertyTypesSource } from '../../../packages/peach-engine/scripts/css-property-types'
import type { Plugin } from 'esbuild'

// the closure of the registrable types in css-tree's grammar data
export function cssPropertyTypes(importer: string): Plugin {
  return {
    name: 'css-property-types',
    setup(builder) {
      builder.onResolve({ filter: /^css-property-types$/ }, () => ({
        path: 'css-property-types',
        namespace: 'css-property-types',
      }))
      builder.onLoad({ filter: /.*/, namespace: 'css-property-types' }, () => ({
        contents: cssPropertyTypesSource(importer),
        loader: 'js',
      }))
    },
  }
}
