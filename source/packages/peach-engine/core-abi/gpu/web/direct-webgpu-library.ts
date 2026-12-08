export function directWebGpuLibrary(source: string): string {
  const names = Array.from(
    source.matchAll(/^\w+ WEBGPU_IMPORT\((\w+)\)/gm),
    (match) => match[1],
  )
  if (!names.length || new Set(names).size !== names.length)
    throw new Error('invalid direct WebGPU import declarations')
  const aliases = names.map(
    (name) => `  peach_gpu_${name}: "=Module['peachWebGpu']['${name}']",`,
  )
  return `addToLibrary({
${aliases.join('\n')}
});
`
}
