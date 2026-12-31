import { existsSync, readFileSync } from 'node:fs'
import { matchesGlob, posix } from 'node:path'
import { dirname, join, relative } from './hostPaths'

function unquoteYamlScalar(raw: string): string {
  const trimmed = raw.trim()
  if (trimmed.length >= 2 && trimmed.startsWith("'") && trimmed.endsWith("'")) {
    return trimmed.slice(1, -1).replaceAll("''", "'")
  }
  if (trimmed.length >= 2 && trimmed.startsWith('"') && trimmed.endsWith('"')) {
    try {
      const parsed: unknown = JSON.parse(trimmed)
      if (typeof parsed === 'string') return parsed
    } catch {
      return trimmed.slice(1, -1)
    }
  }
  return trimmed
}

function stripYamlComment(text: string): string {
  let quote: "'" | '"' | null = null
  for (let i = 0; i < text.length; i++) {
    const ch = text[i]!
    if (quote === "'") {
      if (ch === "'" && text[i + 1] === "'") i++
      else if (ch === "'") quote = null
    } else if (quote === '"') {
      if (ch === '\\') i++
      else if (ch === '"') quote = null
    } else if (ch === "'" || ch === '"') {
      quote = ch
    } else if (ch === '#' && (i === 0 || /\s/.test(text[i - 1]!))) {
      return text.slice(0, i)
    }
  }
  return text
}

function splitFlowItems(body: string): string[] {
  const items: string[] = []
  let start = 0
  let quote: "'" | '"' | null = null
  for (let i = 0; i < body.length; i++) {
    const ch = body[i]!
    if (quote === "'") {
      if (ch === "'" && body[i + 1] === "'") i++
      else if (ch === "'") quote = null
    } else if (quote === '"') {
      if (ch === '\\') i++
      else if (ch === '"') quote = null
    } else if (ch === "'" || ch === '"') {
      quote = ch
    } else if (ch === ',') {
      items.push(body.slice(start, i))
      start = i + 1
    }
  }
  items.push(body.slice(start))
  return items.map(unquoteYamlScalar).filter(Boolean)
}

function parsePnpmWorkspacePackages(source: string): string[] {
  const lines = source.replace(/^\uFEFF/, '').split(/\r?\n/)
  for (let i = 0; i < lines.length; i++) {
    const clean = stripYamlComment(lines[i]!)
    const match = /^packages\s*:(.*)$/.exec(clean)
    if (!match) continue
    const rest = match[1]!.trim()
    if (rest.startsWith('[')) {
      let flow = rest
      while (!flow.includes(']') && i + 1 < lines.length) {
        flow += ' ' + stripYamlComment(lines[++i]!).trim()
      }
      const end = flow.indexOf(']')
      return end > 0 ? splitFlowItems(flow.slice(1, end)) : []
    }
    if (rest) return []
    const items: string[] = []
    for (let j = i + 1; j < lines.length; j++) {
      const line = stripYamlComment(lines[j]!)
      if (!line.trim()) continue
      const item = /^\s*-\s+(.+)$/.exec(line)
      if (item) {
        const value = unquoteYamlScalar(item[1]!)
        if (value) items.push(value)
        continue
      }
      if (!/^\s/.test(line)) break
    }
    return items
  }
  return []
}

function pnpmWorkspacePatterns(directory: string): string[] {
  const file = join(directory, 'pnpm-workspace.yaml')
  if (!existsSync(file)) return []
  return parsePnpmWorkspacePackages(readFileSync(file, 'utf8'))
}

export function workspaceMemberPatterns(directory: string): string[] {
  const pnpm = pnpmWorkspacePatterns(directory)
  if (pnpm.length > 0) return pnpm
  const manifest = join(directory, 'package.json')
  if (!existsSync(manifest)) return []
  const { workspaces } = JSON.parse(readFileSync(manifest, 'utf8'))
  const patterns: unknown = Array.isArray(workspaces) ? workspaces : workspaces?.packages
  return Array.isArray(patterns)
    ? patterns.filter((item) => typeof item === 'string')
    : []
}

export function declaresWorkspaceMember(directory: string, app: string) {
  const member = relative(directory, app)
  if (!member || member.startsWith('..')) return false
  let included = false
  for (const pattern of workspaceMemberPatterns(directory)) {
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
