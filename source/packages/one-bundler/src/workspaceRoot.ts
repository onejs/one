import { existsSync, readFileSync } from 'node:fs'
import { dirname, join, matchesGlob, posix, relative } from 'node:path'
import { posixSeparators } from '@one/host-paths'

export function declaresWorkspaceMember(directory: string, app: string) {
  const manifest = join(directory, 'package.json')
  if (!existsSync(manifest)) return false
  const { workspaces } = JSON.parse(readFileSync(manifest, 'utf8'))
  const patterns: unknown = Array.isArray(workspaces) ? workspaces : workspaces?.packages
  if (!Array.isArray(patterns)) return false
  const member = posixSeparators(relative(directory, app))
  let included = false
  for (const pattern of patterns) {
    if (typeof pattern !== 'string') continue
    const exclude = pattern.startsWith('!')
    const glob = posix.normalize(exclude ? pattern.slice(1) : pattern).replace(/\/$/, '')
    if (!matchesGlob(member, glob)) continue
    if (exclude) return false
    included = true
  }
  return included
}

export function owningWorkspaceRoot(app: string) {
  for (
    let directory = dirname(app);
    directory !== dirname(directory);
    directory = dirname(directory)
  ) {
    if (declaresWorkspaceMember(directory, app)) return directory
  }
  return app
}
