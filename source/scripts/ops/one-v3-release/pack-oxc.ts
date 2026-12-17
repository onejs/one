import { cp, mkdir } from 'node:fs/promises'
import { dirname, join } from 'node:path'

export const oxcVendorPath = 'packages/one-bundler/vendor/oxc'

export async function packOxc(repo: string, output: string) {
  const destination = join(output, oxcVendorPath)
  await mkdir(dirname(destination), { recursive: true })
  await cp(join(repo, oxcVendorPath), destination, { recursive: true })
}
