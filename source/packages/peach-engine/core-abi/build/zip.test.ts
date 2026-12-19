import { expect, test } from 'bun:test'
import {
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  statSync,
} from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { zipTestArchive } from '../../../one-v3/test/zip-archive'
import { extractZip, openZip, readZipEntry, zipEntryNames } from './zip'

function withFolder(use: (folder: string) => void) {
  const folder = mkdtempSync(join(tmpdir(), 'one-zip-'))
  try {
    use(folder)
  } finally {
    rmSync(folder, { recursive: true, force: true })
  }
}

test('an entry reads back stored or deflated, its checksum verified', () => {
  const archive = openZip(
    zipTestArchive([
      {
        name: 'AndroidManifest.xml',
        data: '<manifest package="dev.one.app"/>',
        deflated: true,
      },
      { name: 'classes.jar', data: 'jar' },
    ]),
    'library.aar',
  )
  expect(zipEntryNames(archive)).toEqual(['AndroidManifest.xml', 'classes.jar'])
  expect(readZipEntry(archive, 'AndroidManifest.xml').toString('utf8')).toBe(
    '<manifest package="dev.one.app"/>',
  )
  expect(readZipEntry(archive, 'classes.jar').toString('utf8')).toBe('jar')
})

test('a damaged or missing entry fails naming the archive it came from', () => {
  const archive = openZip(
    zipTestArchive([{ name: 'a.txt', data: 'a', crc: 0 }]),
    'library.aar',
  )
  expect(() => readZipEntry(archive, 'a.txt')).toThrow(
    'library.aar holds a damaged a.txt',
  )
  expect(() => readZipEntry(archive, 'b.txt')).toThrow('library.aar holds no b.txt')
})

test('extraction writes only the chosen entries, below the folder', () => {
  withFolder((folder) => {
    const archive = openZip(
      zipTestArchive([
        { name: 'res/values/strings.xml', data: '<resources/>', deflated: true },
        { name: 'classes.jar', data: 'jar' },
      ]),
      'library.aar',
    )
    extractZip(archive, folder, ['res/values/strings.xml'])
    expect(readFileSync(join(folder, 'res', 'values', 'strings.xml'), 'utf8')).toBe(
      '<resources/>',
    )
    expect(existsSync(join(folder, 'classes.jar'))).toBe(false)
  })
})

test('extraction keeps the permissions an archive made on Unix records, and on Windows, which has none, leaves each file writable', () => {
  withFolder((folder) => {
    extractZip(
      openZip(
        zipTestArchive([
          { name: 'bin/gradle', data: '#!/bin/sh\n', unixMode: 0o100755 },
          { name: 'lib/NOTICE', data: 'notice', unixMode: 0o100444 },
        ]),
        'gradle-bin.zip',
      ),
      folder,
    )
    const permissions = (...path: string[]) =>
      statSync(join(folder, ...path)).mode & 0o777
    expect([permissions('bin', 'gradle'), permissions('lib', 'NOTICE')]).toEqual(
      process.platform === 'win32' ? [0o666, 0o666] : [0o755, 0o444],
    )
  })
})

test('an entry naming a path outside the folder is refused', () => {
  withFolder((folder) => {
    const archive = openZip(
      zipTestArchive([{ name: '../escape.txt', data: 'x' }]),
      'evil.zip',
    )
    const target = join(folder, 'target')
    mkdirSync(target)
    expect(() => extractZip(archive, target)).toThrow(
      'evil.zip names a path outside its folder: ../escape.txt',
    )
    expect(existsSync(join(folder, 'escape.txt'))).toBe(false)
  })
})
