declare global {
  function __peachCall(
    op: 'resolveColor',
    value: string,
    dark: number,
  ): [number, number, number, number]
}

export function semanticColorChannels(value: unknown, dark: boolean) {
  if (
    (process.env.VXRN_PLATFORM === 'macos' || process.env.VXRN_PLATFORM === 'ios') &&
    typeof value === 'object' &&
    value !== null &&
    'semantic' in value
  ) {
    return __peachCall('resolveColor', JSON.stringify(value), Number(dark))
  }
}
