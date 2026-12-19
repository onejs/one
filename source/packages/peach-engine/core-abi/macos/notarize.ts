import { execFileSync } from 'node:child_process'

export function notarizeMacDmg(
  image: string,
  key: { file: string; id: string; issuer: string },
  timeout = '20m',
) {
  // runner-toolchain-platform: darwin
  const receipt = execFileSync(
    'xcrun',
    [
      'notarytool',
      'submit',
      image,
      '--wait',
      '--timeout',
      timeout,
      '--output-format',
      'json',
      '--key',
      key.file,
      '--key-id',
      key.id,
      '--issuer',
      key.issuer,
    ],
    { encoding: 'utf8', windowsHide: true },
  )
  const result: unknown = JSON.parse(receipt)
  if (
    !result ||
    typeof result !== 'object' ||
    !('status' in result) ||
    result.status !== 'Accepted'
  ) {
    console.error(receipt)
    throw new Error('Apple did not accept the notarization submission')
  }
  // runner-toolchain-platform: darwin
  execFileSync('xcrun', ['stapler', 'staple', image], {
    stdio: 'inherit',
    windowsHide: true,
  })
  // runner-toolchain-platform: darwin
  execFileSync('xcrun', ['stapler', 'validate', image], {
    stdio: 'inherit',
    windowsHide: true,
  })
  return receipt
}
