// aapt2's StringBuilder over the decoded text: outside double quotes a run of
// whitespace is one space and the ends are trimmed, an unescaped apostrophe is
// an error; a double quote toggles quoting and is dropped; a backslash escapes
// the next character (\n, \t and \uXXXX, any other character as itself). a
// value beginning with @ or ? must be resolved before compiling its text
export function compileAndroidStringValue(text: string, where: string): string {
  if (/^\s*[@?]/.test(text))
    throw new Error(`${where} is a resource reference, not resolved by Peach yet`)
  const out: { char: string; soft: boolean }[] = []
  let quoted = false
  for (let index = 0; index < text.length; index++) {
    const char = text[index] ?? ''
    if (char === '\\') {
      const next = text[index + 1]
      if (next === undefined) break
      index++
      if (next === 'n') out.push({ char: '\n', soft: false })
      else if (next === 't') out.push({ char: '\t', soft: false })
      else if (next === 'u') {
        const hex = text.slice(index + 1, index + 5)
        if (!/^[0-9a-fA-F]{4}$/.test(hex))
          throw new Error(`${where} has an invalid unicode escape \\u${hex}`)
        out.push({ char: String.fromCharCode(Number.parseInt(hex, 16)), soft: false })
        index += 4
      } else out.push({ char: next, soft: false })
    } else if (char === '"') quoted = !quoted
    else if (char === "'" && !quoted)
      throw new Error(`${where} has an unescaped apostrophe`)
    else if (!quoted && /\s/.test(char)) {
      if (out.at(-1)?.soft !== true) out.push({ char: ' ', soft: true })
    } else out.push({ char, soft: false })
  }
  while (out[0]?.soft) out.shift()
  while (out.at(-1)?.soft) out.pop()
  return out.map((part) => part.char).join('')
}
