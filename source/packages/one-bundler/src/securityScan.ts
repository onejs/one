import { readFile, readdir } from 'node:fs/promises'
import { join, relative } from 'node:path'

const secretPatterns: readonly [string, RegExp][] = [
  ['Anthropic API key', /sk-ant-[A-Za-z0-9_-]{20,}/g],
  ['OpenAI API key', /sk-proj-[A-Za-z0-9_-]{20,}/g],
  ['Stripe secret key', /sk_live_[A-Za-z0-9]{20,}/g],
  ['Stripe webhook secret', /whsec_[A-Za-z0-9]{20,}/g],
  ['GitHub token', /gh[ps]_[A-Za-z0-9]{36,}/g],
  ['GitHub PAT', /github_pat_[A-Za-z0-9_]{20,}/g],
  ['AWS access key', /(?<![A-Za-z0-9])AKIA[0-9A-Z]{16}(?![A-Za-z0-9])/g],
  [
    'Postmark server token',
    /(?:postmark[\w.-]*|ServerClient|server_?token)["']?\s*(?:[:=,]\s*|\(\s*)["'`][0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}["'`]/gi,
  ],
  ['Bearer token assignment', /["']Bearer\s+[A-Za-z0-9_.-]{20,}["']/g],
  [
    'Generic secret assignment',
    /(?:secret|password|api_key|apikey)\s*[:=]\s*["'][A-Za-z0-9_-]{16,}["']/gi,
  ],
  ['BETTER_AUTH_SECRET value', /BETTER_AUTH_SECRET["']\s*[:=]\s*["'][^"']+["']/g],
  ['POSTMARK_SERVER_TOKEN value', /POSTMARK_SERVER_TOKEN["']\s*[:=]\s*["'][^"']+["']/g],
  ['ANTHROPIC_API_KEY value', /ANTHROPIC_API_KEY["']\s*[:=]\s*["'][^"']+["']/g],
]

const accepted: readonly (string | RegExp)[] = [
  /sk_live_your_/,
  /sk_live_your_key/,
  /rk_\w+_\w+/,
  /sk_all_element/,
  /sk_personal_data/,
]

export async function scanBundleForSecrets(
  root: string,
  safePatterns: (string | RegExp)[] = [],
) {
  const matchesSafePattern = [...accepted, ...safePatterns].map((pattern) =>
    typeof pattern === 'string'
      ? (value: string) => pattern === value
      : (value: string) => {
          pattern.lastIndex = 0
          return pattern.test(value)
        },
  )
  const findings: { file: string; line: number; label: string }[] = []
  const entries = await readdir(root, { recursive: true, withFileTypes: true })
  for (const entry of entries) {
    if (!entry.isFile() || !/\.(?:[cm]?js(?:\.map)?|html)$/.test(entry.name)) continue
    const path = join(entry.parentPath, entry.name)
    const contents = await readFile(path, 'utf8')
    for (const [label, pattern] of secretPatterns) {
      for (const match of contents.matchAll(pattern)) {
        if (matchesSafePattern.some((accept) => accept(match[0]))) continue
        const line = (contents.slice(0, match.index).match(/\n/g)?.length ?? 0) + 1
        findings.push({ file: relative(root, path), line, label })
      }
    }
  }
  return findings
}
