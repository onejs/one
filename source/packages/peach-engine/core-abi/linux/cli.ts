import { join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { buildInstalledDesktopApp } from '../desktop/cli'
import { linuxArch, linuxRuntimeFiles, verifyLinuxRuntime } from './runtime'

export async function buildInstalledLinuxApp(
  toolDirectory: string,
  args = process.argv.slice(2),
) {
  if (process.platform !== 'linux')
    throw new Error('One Linux builds require a Linux host')
  const { positionals, values } = parseArgs({
    allowPositionals: true,
    args,
    options: {
      out: { type: 'string', default: '.one/native' },
      runtime: { type: 'string' },
      project: { type: 'string', default: process.cwd() },
    },
  })
  if (positionals.length && (positionals.length !== 1 || positionals[0] !== 'linux'))
    throw new Error('usage: one-native linux [--runtime <directory>] [--out <directory>]')
  const arch = linuxArch()
  const output = await buildInstalledDesktopApp(toolDirectory, {
    ...values,
    platform: 'linux',
    root: resolve(values.project),
    verify(directory, abi) {
      if (verifyLinuxRuntime(directory, abi).arch !== arch)
        throw new Error('The One Linux runtime does not match this host architecture')
      return linuxRuntimeFiles
    },
  })
  return join(output, positionals.length ? 'run' : 'one-linux-host')
}
