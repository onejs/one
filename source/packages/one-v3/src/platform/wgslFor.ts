type Declaration = { name: string; text: string; uses: string[] }

const parsed = new Map<string, { directives: string; declarations: Declaration[] }>()

function parse(source: string) {
  const code = source
    .replace(/\/\/[^\n]*/g, '')
    .replace(/\/\*[^]*?\*\//g, ' ')
    .replace(/[ \t]*\n\s*/g, '\n')
  let directives = ''
  const declarations: Declaration[] = []
  let start = 0
  let depth = 0
  for (const { 0: mark, index } of code.matchAll(/[{};]/g)) {
    if (mark === '{') depth++
    else if (mark === '}') depth--
    if (depth || mark === '{') continue
    const text = code.slice(start, index + 1).trim()
    start = index + 1
    if (/^(?:enable|requires|diagnostic)\b/.test(text)) directives += `${text}\n`
    const name = /\b(?:fn|struct|alias|const|override|var(?:\s*<[^>]*>)?)\s+(\w+)/.exec(
      text,
    )
    if (name)
      declarations.push({ name: name[1]!, text, uses: text.match(/\b[A-Za-z_]\w*/g)! })
  }
  return { directives, declarations }
}

// the part of a shader that one entry point uses. two materials often share a vertex half and
// differ only in code around it, which is enough to make WebKit compile that half again.
export function wgslFor(code: string, roots: string[]) {
  let module = parsed.get(code)
  if (!module) parsed.set(code, (module = parse(code)))
  const byName = new Map(module.declarations.map((d) => [d.name, d]))
  const used = new Set(roots)
  for (const name of used)
    for (const use of byName.get(name)?.uses ?? []) if (byName.has(use)) used.add(use)
  return (
    module.directives +
    module.declarations
      .filter((d) => used.has(d.name))
      .map((d) => d.text)
      .join('\n')
  )
}
