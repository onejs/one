type SvgPath = typeof import('svgpath')
declare function require(id: 'svgpath'): SvgPath | { default: SvgPath }

function segments(data: string) {
  const commands: { command: string; values: number[] }[] = []
  const mod = require('svgpath')
  const path = (typeof mod === 'function' ? mod : mod.default)(data)
  if ('err' in path && path.err) throw new Error(String(path.err))
  path.iterate(([command, ...values]) => {
    if (command.toLowerCase() === 'r' || !values.every(Number.isFinite))
      throw new Error('invalid SVG path for morphing')
    commands.push({ command, values })
  })
  return commands
}

export function morphPath(from: string, to: string): (progress: number) => string {
  const start = segments(from)
  const end = segments(to)
  if (
    start.length !== end.length ||
    start.some(({ command }, index) => command !== end[index]!.command)
  )
    throw new Error('morph paths must have matching SVG commands')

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
