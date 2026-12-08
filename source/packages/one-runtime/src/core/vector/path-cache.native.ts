declare global {
  function __peachValue(op: 'svgPathCommands', data: string): readonly number[] | null
}

export function cachedSvgPathCommands(data: string): readonly number[] {
  const words = __peachValue('svgPathCommands', data)
  if (!words) throw new Error('unexpanded vector path command')
  return words
}
