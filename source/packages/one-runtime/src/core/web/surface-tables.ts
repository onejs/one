export type Definition = { id: number; committed?: boolean }
export type ClassTable = Map<string, Definition>

type SurfaceTables = {
  classes: ClassTable
  templates?: WeakMap<Uint8Array, Definition>
  nextTemplate: number
}

const tables = new WeakMap<object, Map<number, SurfaceTables>>()

export function surfaceTables(core: object, surface: number) {
  let surfaces = tables.get(core)
  if (!surfaces) {
    surfaces = new Map()
    tables.set(core, surfaces)
  }
  let table = surfaces.get(surface)
  if (!table) {
    table = { classes: new Map(), nextTemplate: 0 }
    surfaces.set(surface, table)
  }
  return table
}

export function clearSurfaceTables(core: object, surface: number) {
  tables.get(core)?.delete(surface)
}
