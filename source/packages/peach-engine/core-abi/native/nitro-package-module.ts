import {
  lstatSync,
  mkdirSync,
  readdirSync,
  readlinkSync,
  symlinkSync,
  unlinkSync,
  writeFileSync,
} from 'node:fs'
import { basename, join } from 'node:path'

export function nitroPackageModule(
  root: string,
  output: string,
  module: string,
  bridge: string,
) {
  const headers = join(output, 'nitro-include', module)
  mkdirSync(headers, { recursive: true })
  const source = join(root, 'nitrogen/generated')
  const files = ['shared/c++', 'ios/c++', 'ios'].flatMap((directory) =>
    readdirSync(join(source, directory))
      .filter((file) => file.endsWith('.hpp'))
      .map((file) => join(source, directory, file)),
  )
  files.push(join(output, module + '-Swift.h'))
  for (const file of files) {
    const header = join(headers, basename(file))
    const current = lstatSync(header, { throwIfNoEntry: false })
    if (current?.isSymbolicLink() && readlinkSync(header) === file) continue
    if (current) unlinkSync(header)
    symlinkSync(file, header)
  }
  const umbrella = module + 'Module.h'
  const moduleMap = join(headers, 'module.modulemap')
  writeFileSync(
    join(headers, umbrella),
    `#import <UIKit/UIKit.h>\n#include "${basename(bridge)}"\n`,
  )
  writeFileSync(
    moduleMap,
    `module ${module} { umbrella header "${umbrella}" export * }\n`,
  )
  return moduleMap
}
