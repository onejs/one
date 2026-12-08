import { readFileSync } from 'node:fs'
import { join } from 'node:path'
import { parseEnv } from 'node:util'

export function readEnvironmentFiles(root: string, mode: string) {
  const parsed: Record<string, string> = {}
  for (const name of ['.env', '.env.local', `.env.${mode}`, `.env.${mode}.local`]) {
    try {
      Object.assign(parsed, parseEnv(readFileSync(join(root, name), 'utf8')))
    } catch (error) {
      if (!(error instanceof Error && 'code' in error && error.code === 'ENOENT'))
        throw error
    }
  }
  const processEnv = Object.fromEntries(
    Object.entries(process.env).flatMap(([key, value]) =>
      value === undefined ? [] : [[key, value]],
    ),
  )
  return expand(parsed, processEnv)
}

// dotenv-expand 12: the innermost ${...} expands first, with :-, -, :+ and +, from the
// environment and then the keys above it; a key already in the environment keeps that value
function expand(parsed: Record<string, string>, environment: Record<string, string>) {
  const out: Record<string, string> = {}
  for (const [key, raw] of Object.entries(parsed)) {
    let value = environment[key]
    if (value === undefined) {
      const known = { ...out, ...environment }
      const pattern = /(?<!\\)\$\{([^{}]+)\}|(?<!\\)\$([A-Za-z_]\w*)/g
      const seen = new Set<string>()
      value = raw
      for (let match = pattern.exec(value); match; match = pattern.exec(value)) {
        seen.add(value)
        const [template, braced, bare] = match
        const expression = braced ?? bare
        const operator = expression.match(/:\+|\+|:-|-/)?.[0]
        const [name, ...rest] = operator ? expression.split(operator) : [expression]
        const fallback = operator ? rest.join(operator) : ''
        const found = known[name]
        value = value.replace(
          template,
          operator === ':+' || operator === '+'
            ? found
              ? fallback
              : ''
            : found && !seen.has(found)
              ? found
              : fallback,
        )
        if (value === out[name]) break
        pattern.lastIndex = 0
      }
    }
    out[key] = value.replace(/\\\$/g, '$')
  }
  return out
}
