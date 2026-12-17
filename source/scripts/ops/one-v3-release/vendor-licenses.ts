import { cp, mkdir, readdir } from 'node:fs/promises'
import { join } from 'node:path'

export async function copyVendorLicenses(
  repo: string,
  output: string,
  inputs: Iterable<string>,
) {
  const packages = new Set<string>()
  for (const input of inputs) {
    const lastModules = input.lastIndexOf('node_modules/')
    if (lastModules === -1) continue
    const from = lastModules + 'node_modules/'.length
    const parts = input.slice(from).split('/')
    const name = parts.slice(0, parts[0].startsWith('@') ? 2 : 1).join('/')
    packages.add(input.slice(0, from) + name)
  }
  for (const path of packages) {
    const directory = join(repo, path)
    const { name, version } = await Bun.file(join(directory, 'package.json')).json()
    const licenses = (await readdir(directory)).filter((file) =>
      /^(licen[sc]e|copying|notice)([.-]|$)/i.test(file),
    )
    const destination = join(output, `${name}@${version}`)
    await mkdir(destination, { recursive: true })
    if (!licenses.length) {
      const notice = join(import.meta.dir, 'licenses', `${name}@${version}.txt`)
      if (!(await Bun.file(notice).exists()))
        throw new Error(`missing license for ${name}@${version}`)
      await cp(notice, join(destination, 'LICENSE'))
      continue
    }
    for (const file of licenses) await cp(join(directory, file), join(destination, file))
  }
}
