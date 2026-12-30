import { readFile } from 'node:fs/promises'
import { join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { loadOneOptions, resolveAppleApp } from '@one/bundler/project-options'
import { requireWindowsReleaseHost } from '@one/native-engine/native-hosts'
import { buildInstalledDesktopApp } from '../desktop/cli'
import { packageWindowsApp, windowsRelease } from './package'
import { verifyWindowsRuntime, windowsHostExecutable } from './runtime'

export async function openWindowsDevHost(
  root: string,
  runtime: string,
  title: string,
  server: URL,
) {
  const tools = resolve(import.meta.dirname, '../../../..')
  const abi = await readFile(join(tools, 'core-abi-version'), 'utf8')
  await verifyWindowsRuntime(runtime, abi.trim())
  const bundle = new URL('/native.bundle', server)
  if (bundle.hostname === '0.0.0.0') bundle.hostname = '127.0.0.1'
  if (bundle.hostname === '[::]') bundle.hostname = '[::1]'
  return Bun.spawn([join(runtime, windowsHostExecutable), title, '--app', bundle.href], {
    cwd: root,
    stdio: ['pipe', 'inherit', 'inherit'],
  })
}

export async function buildInstalledWindowsApp(toolDirectory: string, args: string[]) {
  requireWindowsReleaseHost()
  const { values } = parseArgs({
    args,
    options: {
      out: { type: 'string', default: '.one/native' },
      runtime: { type: 'string' },
      project: { type: 'string', default: process.cwd() },
      version: { type: 'string' },
      'signing-identity': { type: 'string' },
      'update-feed': { type: 'string' },
    },
  })
  const root = resolve(values.project)
  const release = windowsRelease(
    values.version,
    values['signing-identity'],
    values['update-feed'],
  )
  const output = await buildInstalledDesktopApp(toolDirectory, {
    out: values.out,
    runtime: values.runtime,
    platform: 'windows',
    root,
    verify: async (directory, abi) => (await verifyWindowsRuntime(directory, abi)).files,
  })
  if (!release) return join(output, windowsHostExecutable)
  const { native } = await loadOneOptions(root)
  return packageWindowsApp(
    root,
    output,
    resolveAppleApp(root, native ? native.app : undefined),
    release,
  )
}
