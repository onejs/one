import { relative, resolve, type win32 } from 'node:path'
import { leavesFolder, posixSeparators } from '@one/host-paths'
import { insideNestedProject } from './sources'
import type { Diagnostic } from './types'

type HostPaths = Pick<typeof win32, 'relative' | 'resolve'>

// the type checker's errors in the app's own files, named `/`-separated from the root
export function typeDiagnostics(
  outputText: string,
  root: string,
  config: string,
  exists: (path: string) => boolean,
  paths: HostPaths = { relative, resolve },
) {
  const diagnostics: Diagnostic[] = []
  let recognized = false
  let last: Diagnostic | undefined
  for (const output of outputText.split(/\r?\n/)) {
    const match = /^(?:(.+)\((\d+),(\d+)\): )?error (TS\d+): (.+)$/.exec(output)
    if (!match) {
      // indented lines elaborate the error above, such as why each overload failed
      if (last && /^\s/.test(output)) last.message += '\n' + output.trimEnd()
      else last = undefined
      continue
    }
    recognized = true
    last = undefined
    const [, file, line, column, code, message] = match
    const rel = posixSeparators(paths.relative(root, paths.resolve(root, file ?? config)))
    // skip dependency source and nested projects; dependency declarations only
    // report with skipLibCheck off, so they show
    if (
      leavesFolder(rel) || rel.startsWith('node_modules/')
        ? !rel.endsWith('.d.ts')
        : insideNestedProject(rel, exists)
    )
      continue
    last = {
      code: code!,
      severity: 'error',
      file: rel,
      line: Number(line ?? '1'),
      column: Number(column ?? '1'),
      message: message!,
    }
    diagnostics.push(last)
  }
  return { diagnostics, recognized }
}
