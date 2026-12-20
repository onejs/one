import { dirname } from 'node:path'
const base = { esm: true, conditionNames: [], extensions: ['.js', '.json'], mainFields: ['main'], aliasFields: [], exports: true, extensionAliases: [], aliases: [] as { name: string; target: string }[], workspaceSource: false, typeDeclarations: false }
const exe = process.execPath
const run = (specifier: string, from: string, profile: object) => Reflect.apply(Bun.resolveSync, Bun, [specifier, from, profile])
const cases: Record<string, () => unknown> = {
  package: () => run('react', process.cwd(), base),
  relative: () => run('./package.json', process.cwd(), base),
  absoluteBackslash: () => run(exe, dirname(exe), base),
  absoluteForward: () => run(exe.replaceAll('\\', '/'), dirname(exe), base),
  absoluteFromCwd: () => run(exe, process.cwd(), base),
  alias: () => run('@one/probe', dirname(exe), { ...base, aliases: [{ name: '@one/probe', target: exe }] }),
  aliasForward: () => run('@one/probe', dirname(exe), { ...base, aliases: [{ name: '@one/probe', target: exe.replaceAll('\\', '/') }] }),
  missing: () => run('not-a-package-xyz', process.cwd(), base),
}
const name = process.argv[2]!
try { console.log(name, '->', cases[name]!()) } catch (error) { console.log(name, 'threw', String(error)) }
