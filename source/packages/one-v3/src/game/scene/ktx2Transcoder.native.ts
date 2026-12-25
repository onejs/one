import type { Transcode } from './ktx2'

declare global {
  var __peachTranscodeKtx2: Transcode | undefined
}

export const transcode: Transcode = (bytes, astc) => {
  const run = globalThis.__peachTranscodeKtx2
  if (!run) throw new Error('KTX2 textures need a newer One app build')
  return run(bytes, astc)
}
