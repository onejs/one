import { createRequire } from 'node:module'
import { registrationTypeNames } from '../../one-runtime/src/core/web/css-property-compiler'

// the closure of the registrable types in css-tree's grammar data, omitting
// the ~150 KB MDN property tables that @property registration never reads.
export function cssPropertyTypesSource(importer: string): string {
  const data: { types: Record<string, string>; units?: Record<string, string[]> } =
    createRequire(importer)('css-tree/definition-syntax-data')
  const types: Record<string, string> = {}
  const pending = [...registrationTypeNames]
  for (let name = pending.pop(); name; name = pending.pop()) {
    const syntax = data.types[name]
    if (syntax === undefined || name in types) continue
    types[name] = syntax
    for (const [, reference] of syntax.matchAll(/<([^<>'\s[]+)/g))
      pending.push(reference!)
  }
  return `export const types = ${JSON.stringify(types)}\nexport const units = ${JSON.stringify(data.units)}`
}
