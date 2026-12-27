import { join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { requireWindowsReleaseHost } from '@one/native-engine/native-hosts'
import { buildInstalledDesktopApp } from '../desktop/cli'
import { verifyWindowsRuntime, windowsHostExecutable } from './runtime'

export async function buildInstalledWindowsApp(toolDirectory: string, args: string[]) {
  requireWindowsReleaseHost()
  const { values } = parseArgs({
    args,
    options: {
      out: { type: 'string', default: '.one/native' },
      runtime: { type: 'string' },
      project: { type: 'string', default: process.cwd() },
    },
  })
  const output = await buildInstalledDesktopApp(toolDirectory, {
    ...values,
    platform: 'windows',
    root: resolve(values.project),
    verify: async (directory, abi) => (await verifyWindowsRuntime(directory, abi)).files,
  })
  return join(output, windowsHostExecutable)
}
