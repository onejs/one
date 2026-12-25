import { frameworkFile } from '@one/bundler/framework-files'
import { dirname, modulePath } from '@one/bundler/host-paths'

const joined = frameworkFile('packages/one-runtime/src/web/react-dom.ts')

// an import of react-dom goes through the module that joins One's renderer to it, which alone takes the package
export function reactDOMResolver(require: NodeJS.Require, roots: readonly string[]) {
  const folders = new Set(roots)
  return (importer: string) => {
    if (importer === joined)
      return modulePath(require.resolve('react-dom', { paths: [...folders] }))
    folders.add(dirname(importer))
    return joined
  }
}
