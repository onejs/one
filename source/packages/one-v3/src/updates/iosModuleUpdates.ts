import { createHash } from 'node:crypto'
import { dirname, isAbsolute, relative } from 'node:path'
import { frameworkFile } from '@one/bundler/framework-files'
import type { NativeAotGraph, NativeAotModule } from '@one/native-engine/types'

const frameworkRoot = frameworkFile('.')

// the module that exposes every compiled app module, the app module the boot
// imports, and the directory the generated files live in
export interface IOSModuleUpdateBindings {
  bindings: string
  app: string
  output: string
}

// what an installed build contains, recorded when it is built
export interface IOSModuleContract {
  app: string
  dom: string | null
  define: Record<string, string>
  modules: Record<string, { hash: string; imports: string[] }>
}

// what the publisher matches against the installed build's Info.plist
export function moduleContractHash(contract: string) {
  return createHash('sha256').update(contract).digest('base64url')
}

// the build id of the app's DOM components, which module updates cannot replace
export async function domBuildId(assets: ReadonlyMap<string, Blob> | undefined) {
  const manifest = assets?.get('manifest.json')
  if (!manifest) return null
  const parsed: unknown = JSON.parse(await manifest.text())
  if (
    !parsed ||
    typeof parsed !== 'object' ||
    !('buildId' in parsed) ||
    typeof parsed.buildId !== 'string'
  )
    throw new Error('the DOM component manifest has no build id')
  return parsed.buildId
}

// the two machines check out the app at different paths
function portable(root: string, output: string, workspace: string, text: string) {
  return (
    [
      [output, '<gen>'],
      [root, '<app>'],
      [frameworkRoot, '<one>'],
      [workspace, '<workspace>'],
    ] as const
  )
    .toSorted((a, b) => b[0].length - a[0].length)
    .reduce((result, [place, name]) => result.replaceAll(place, name), text)
}

// keys stay the same between the machine that builds the app and the one that
// publishes its update
function moduleKey(root: string, output: string, workspace: string, file: string) {
  if (!isAbsolute(file)) return portable(root, output, workspace, file)
  const generated = relative(output, file)
  if (!generated.startsWith('../')) return 'gen:' + generated
  const packageBoundary = '/node_modules/'
  const installed = file.indexOf(packageBoundary)
  if (installed !== -1) return 'package:' + file.slice(installed + packageBoundary.length)
  const application = relative(root, file)
  if (!application.startsWith('../')) return 'app:' + application
  const framework = relative(frameworkRoot, file)
  if (!framework.startsWith('../')) return 'one:' + framework
  return 'workspace:' + relative(workspace, file)
}

// the directory holding the app and every source module outside it, which both
// machines lay out the same way
function sharedRoot(root: string, output: string, ids: readonly string[]) {
  let shared = root
  for (const id of ids) {
    if (
      !isAbsolute(id) ||
      id.includes('/node_modules/') ||
      !relative(output, id).startsWith('../') ||
      !relative(frameworkRoot, id).startsWith('../')
    )
      continue
    while (relative(shared, id).startsWith('../')) shared = dirname(shared)
  }
  return shared
}

function appModules(
  graph: NativeAotGraph,
  root: string,
  { app, output }: IOSModuleUpdateBindings,
  dom: string | null,
) {
  const modules = new Map(graph.modules.map((module) => [module.id, module]))
  const workspace = sharedRoot(root, output, [...modules.keys()])
  const key = (id: string) => moduleKey(root, output, workspace, id)
  const keyed = new Map<string, NativeAotModule>()
  const pending = [app]
  while (pending.length) {
    const id = pending.pop()!
    const module = modules.get(id)
    if (!module) throw new Error(`missing module update dependency: ${id}`)
    if (keyed.has(key(id))) continue
    keyed.set(key(id), module)
    pending.push(...Object.values(module.dependencies))
  }
  const contract: IOSModuleContract = {
    app: key(app),
    dom,
    define: graph.define,
    modules: {},
  }
  for (const [moduleKey, module] of keyed) {
    const imports = [...new Set(Object.values(module.dependencies).map(key))].sort()
    const contents = portable(root, output, workspace, module.contents)
    const hash = createHash('sha256')
      .update(JSON.stringify([module.format ?? 'esm', module.loader, imports, contents]))
      .digest('base64url')
    contract.modules[moduleKey] = { hash, imports }
  }
  return { contract, keyed }
}

// at build time: the bindings module imports every compiled app module by key
export function bindIOSModuleUpdates(
  graph: NativeAotGraph,
  root: string,
  bindings: IOSModuleUpdateBindings,
  dom: string | null,
) {
  const bindingModule = graph.modules.find((module) => module.id === bindings.bindings)
  if (!bindingModule) throw new Error('the native module update bindings did not resolve')
  const { contract, keyed } = appModules(graph, root, bindings, dom)
  bindingModule.dependencies = Object.fromEntries(
    [...keyed].map(([key, module]) => [key, module.id]),
  )
  bindingModule.contents = `export const embeddedModules = {
${[...keyed]
  .map(([key, module]) => {
    const specifier = JSON.stringify(key)
    const load =
      module.format === 'cjs'
        ? `async () => require(${specifier})`
        : `() => import(${specifier})`
    return `  [${specifier}]: ${load},`
  })
  .join('\n')}
}
`
  return contract
}

// at publish time: the app module, every module that changed since the
// installed build and every module that imports one of them run as source; the
// rest stay compiled. importers of a source module are source too, so no
// compiled module holds an older copy of one. undefined means only a whole-app
// update can carry the change.
export function iosModuleUpdate(
  graph: NativeAotGraph,
  root: string,
  bindings: IOSModuleUpdateBindings,
  dom: string | null,
  installed: IOSModuleContract,
) {
  if (dom !== installed.dom) return undefined
  const { contract, keyed } = appModules(graph, root, bindings, dom)
  if (contract.app !== installed.app) return undefined
  const changedDefines = Object.keys({ ...installed.define, ...contract.define }).filter(
    (name) => installed.define[name] !== contract.define[name],
  )
  const importers = new Map<string, string[]>()
  for (const [key, { imports }] of Object.entries(contract.modules))
    for (const target of imports)
      importers.set(target, [...(importers.get(target) ?? []), key])
  const pending = [contract.app]
  for (const [key, { hash }] of Object.entries(contract.modules))
    if (
      installed.modules[key]?.hash !== hash ||
      changedDefines.some((name) => keyed.get(key)!.contents.includes(name))
    )
      pending.push(key)
  const source = new Set<string>()
  while (pending.length) {
    const key = pending.pop()!
    if (source.has(key)) continue
    source.add(key)
    pending.push(...(importers.get(key) ?? []))
  }
  // compiled modules the source imports load first, in the order the app
  // evaluates them, so their side effects keep their original order
  const order: string[] = []
  const visited = new Set<string>()
  const visit = (key: string) => {
    if (visited.has(key)) return
    visited.add(key)
    for (const target of contract.modules[key].imports) visit(target)
    if (!source.has(key)) order.push(key)
  }
  visit(contract.app)
  const compiled = new Map<string, string>()
  for (const [key, module] of keyed) if (!source.has(key)) compiled.set(module.id, key)
  return {
    sourceModules: source.size,
    compiledModules: compiled.size,
    order,
    embeddedModule: (id: string) => compiled.get(id),
  }
}
