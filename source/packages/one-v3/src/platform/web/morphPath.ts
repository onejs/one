type PathSegment = {
  command: string
  values: number[]
}

const PARAM_COUNT: Record<string, number> = {
  Z: 0,
  z: 0,
  H: 1,
  h: 1,
  V: 1,
  v: 1,
  M: 2,
  m: 2,
  L: 2,
  l: 2,
  T: 2,
  t: 2,
  S: 4,
  s: 4,
  Q: 4,
  q: 4,
  C: 6,
  c: 6,
  A: 7,
  a: 7,
}

const NUMBER_RE = /^[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?/

function skipSeparators(data: string, index: number, allowComma: boolean): number {
  let seenComma = false
  while (index < data.length) {
    const code = data.charCodeAt(index)
    if (code === 32 || code === 9 || code === 10 || code === 13 || code === 12) {
      index += 1
      continue
    }
    if (allowComma && !seenComma && code === 44) {
      seenComma = true
      index += 1
      continue
    }
    break
  }
  return index
}

function parseSegments(data: string): PathSegment[] {
  const segments: PathSegment[] = []
  let index = skipSeparators(data, 0, false)
  let command = ''

  while (index < data.length) {
    const char = data[index]!
    const isLetter = (char >= 'A' && char <= 'Z') || (char >= 'a' && char <= 'z')
    if (isLetter) {
      if (!(char in PARAM_COUNT)) {
        throw new Error('invalid SVG path for morphing')
      }
      command = char
      index += 1
    } else if (!command || command === 'Z' || command === 'z') {
      throw new Error('invalid SVG path for morphing')
    } else if (command === 'M') {
      command = 'L'
    } else if (command === 'm') {
      command = 'l'
    }

    const count = PARAM_COUNT[command]!
    if (count === 0) {
      segments.push({ command, values: [] })
      index = skipSeparators(data, index, false)
      continue
    }

    const values: number[] = []
    for (let arg = 0; arg < count; arg += 1) {
      index = skipSeparators(data, index, arg > 0)
      if ((command === 'A' || command === 'a') && (arg === 3 || arg === 4)) {
        const flag = data[index]
        if (flag !== '0' && flag !== '1') {
          throw new Error('invalid SVG path for morphing')
        }
        values.push(flag === '1' ? 1 : 0)
        index += 1
        continue
      }
      const match = NUMBER_RE.exec(data.slice(index))
      if (!match) throw new Error('invalid SVG path for morphing')
      const value = Number(match[0])
      if (!Number.isFinite(value)) throw new Error('invalid SVG path for morphing')
      values.push(value)
      index += match[0].length
    }
    segments.push({ command, values })
    index = skipSeparators(data, index, true)
  }

  return segments
}

export function morphPath(from: string, to: string): (progress: number) => string {
  const start = parseSegments(from)
  const end = parseSegments(to)
  if (
    start.length !== end.length ||
    start.some(({ command }, index) => command !== end[index]!.command)
  ) {
    throw new Error('morph paths must have matching SVG commands')
  }

  return (progress) => {
    if (!Number.isFinite(progress)) throw new Error('morph progress must be finite')
    if (progress <= 0) return from
    if (progress >= 1) return to
    return start
      .map(({ command, values }, index) => {
        const target = end[index]!.values
        const arc = command === 'A' || command === 'a'
        const points = values.map((value, argument) =>
          arc && (argument === 3 || argument === 4)
            ? progress < 0.5
              ? value
              : target[argument]!
            : (1 - progress) * value + progress * target[argument]!,
        )
        return [command, ...points].join(' ')
      })
      .join(' ')
  }
}
