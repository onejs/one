declare global {
  function __peachCall(
    op: 'getImageSize',
    source: string,
  ): Promise<{
    width: number
    height: number
  }>
}

export function getImageSize(source: string) {
  return __peachCall('getImageSize', source)
}
