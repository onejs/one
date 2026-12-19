import { expect, test } from 'bun:test'
import { readZip } from './skin/zip'
import {
  forwardSlashEntryNames,
  readZipDirectory,
  type ZipDirectory,
  zipEntryData,
} from './zip'
import { zipTestArchive } from '../test/zip-archive'

const entryNamed = (directory: ZipDirectory, name: string) => {
  const entry = directory.entries.find((candidate) => candidate.name === name)
  if (!entry) throw new Error(`no ${name} in the directory`)
  return entry
}

test('the directory names each entry, how it is stored and the mode Unix recorded', () => {
  const directory = readZipDirectory(
    zipTestArchive([
      { name: 'bin/gradle', data: '#!/bin/sh\n', unixMode: 0o100755 },
      { name: 'lib/notes.txt', data: 'notes '.repeat(40), deflated: true },
    ]),
  )
  expect(
    directory.entries.map(({ name, method, encrypted, unixMode }) => ({
      name,
      method,
      encrypted,
      unixMode,
    })),
  ).toEqual([
    { name: 'bin/gradle', method: 'stored', encrypted: false, unixMode: 0o100755 },
    { name: 'lib/notes.txt', method: 'deflated', encrypted: false, unixMode: undefined },
  ])
  expect(
    new TextDecoder().decode(
      zipEntryData(directory, entryNamed(directory, 'bin/gradle')),
    ),
  ).toBe('#!/bin/sh\n')
})

test('an archive with no entries is its end record alone', () => {
  const empty = zipTestArchive([])
  expect(empty.length).toBe(22)
  expect(readZipDirectory(empty).entries).toEqual([])
})

test('a ZIP64 archive is refused rather than misread', () => {
  const archive = zipTestArchive([])
  new DataView(archive.buffer, archive.byteOffset).setUint16(10, 0xffff, true)
  expect(() => readZipDirectory(archive)).toThrow('zip64 archives are not supported')
})

test('a skin reads stored and deflated entries and passes over one past its limit', async () => {
  const archive = zipTestArchive([
    { name: 'skin.json', data: '{"sheets":[]}', deflated: true },
    { name: 'sheet.png', data: 'png'.repeat(20) },
  ])
  const files = await readZip(new Uint8Array(archive).buffer, () => true, 32)
  expect([...files.keys()]).toEqual(['skin.json'])
  expect(files.get('skin.json')).toEqual(new TextEncoder().encode('{"sheets":[]}'))
})

test('entry names written with backslashes read with forward slashes, their data intact', () => {
  const bytes = zipTestArchive([
    { name: 'AndroidManifest.xml', data: '<manifest/>' },
    { name: 'assets/fonts\\font.ttf', data: 'font' },
    { name: 'assets/one-native-assets\\icons\\a.png', data: 'image' },
  ])
  expect(forwardSlashEntryNames(bytes)).toBe(2)
  const directory = readZipDirectory(bytes)
  expect(directory.entries.map(({ name }) => name)).toEqual([
    'AndroidManifest.xml',
    'assets/fonts/font.ttf',
    'assets/one-native-assets/icons/a.png',
  ])
  const text = (name: string) =>
    new TextDecoder().decode(zipEntryData(directory, entryNamed(directory, name)))
  expect(text('assets/fonts/font.ttf')).toBe('font')
  expect(text('assets/one-native-assets/icons/a.png')).toBe('image')
  // the local header's copy of each name too, which a streaming reader takes
  expect(bytes.includes(0x5c)).toBe(false)
})
