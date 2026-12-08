import { readFile } from 'node:fs/promises'
import { basename } from 'node:path'
import { frameworkFile } from '@one/bundler/framework-files'

export async function createWebDevtools(root: string, includeUI: boolean) {
  const entry = await readFile(
    frameworkFile('packages/one-native-engine/src/devtools/entry.mjs'),
    'utf8',
  )
  if (!includeUI) return entry
  const [devtools, inspector] = await Promise.all([
    readFile(
      frameworkFile('packages/one-native-engine/src/devtools/devtools.mjs'),
      'utf8',
    ),
    readFile(
      frameworkFile('packages/one-native-engine/src/devtools/source-inspector.mjs'),
      'utf8',
    ),
  ])
  return `window.__oneProjectRoot=${JSON.stringify(basename(root))};\n${entry}\n${devtools}\n${inspector}`
}
