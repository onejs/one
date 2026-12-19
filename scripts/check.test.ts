import { expect, test } from 'bun:test'
import { mkdtemp } from 'node:fs/promises'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { removeRetrying } from '../source/packages/one-host-paths/src/hostFiles'
import { packedFiles } from './check'

test('a packed tarball lists each file by the path it installs at, on every host', async () => {
  const directory = await mkdtemp(join(tmpdir(), 'one-check-test-'))
  try {
    const tarball = join(directory, 'one-3.0.0.tgz')
    await Bun.Archive.write(
      tarball,
      {
        'package/package.json': '{}',
        'package/dist-lib/node_modules/react/package.json': '{}',
      },
      { compress: 'gzip' },
    )
    expect((await packedFiles(tarball)).sort()).toEqual([
      'dist-lib/node_modules/react/package.json',
      'package.json',
    ])
  } finally {
    await removeRetrying(directory, { recursive: true, force: true })
  }
})
