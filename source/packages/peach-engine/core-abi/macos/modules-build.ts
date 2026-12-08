import { readdirSync } from 'node:fs'
import { join } from 'node:path'

export function macModuleInputs(repo: string, sqlite: boolean) {
  const sqliteRoot = join(repo, 'node_modules/@op-engineering/op-sqlite/cpp')
  return {
    sources: sqlite
      ? readdirSync(sqliteRoot)
          .filter((file) => file.endsWith('.cpp'))
          .map((file) => join(sqliteRoot, file))
      : [],
    flags: [
      '-DPEACH_MAC_SQLITE=' + Number(sqlite),
      ...(sqlite ? ['-DOP_SQLITE_USE_PHONE_VERSION=1', '-I' + sqliteRoot] : []),
    ],
    link: sqlite ? ['-lsqlite3'] : [],
  }
}
