// these sdk modules declare c exports without c++ linkage guards. importing
// their unchanged headers as extern_c keeps their actual c abi under interop.
import { existsSync, mkdirSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'

const FRAMEWORKS = ['CarPlay', 'GameController', 'AVFoundation', 'AuthenticationServices']

// api notes live in the sdk frameworks, not beside our external modulemap.
// keep their swift names and private declarations required by the overlays.
const frameworkHeaders = (sdkRoot: string, framework: string) =>
  join(sdkRoot, 'System/Library/Frameworks', `${framework}.framework/Headers`)
const frameworksIn = (sdkRoot: string) =>
  FRAMEWORKS.filter((framework) =>
    existsSync(join(frameworkHeaders(sdkRoot, framework), framework + '.h')),
  )

export function cLinkageSwiftFlags(moduleMap: string, sdkRoot: string): string[] {
  return [
    '-Xcc',
    `-fmodule-map-file=${moduleMap}`,
    ...frameworksIn(sdkRoot).flatMap((framework) => [
      '-Xcc',
      '-iapinotes-modules',
      '-Xcc',
      frameworkHeaders(sdkRoot, framework),
    ]),
  ]
}

export function writeCLinkageModules(dir: string, sdkRoot: string): string {
  mkdirSync(dir, { recursive: true })
  const path = join(dir, 'module.modulemap')
  // the original umbrella owns every sdk header. a wrapper umbrella instead
  // lets frameworks importing individual headers redeclare their native types.
  writeFileSync(
    path,
    frameworksIn(sdkRoot)
      .map(
        (framework) => `framework module ${framework} [system] [extern_c] {
  umbrella header ${JSON.stringify(join(frameworkHeaders(sdkRoot, framework), framework + '.h'))}
  link framework "${framework}"
  export *
  module * { export * }
}
`,
      )
      .join('\n'),
  )
  return path
}
