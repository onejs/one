import { expect, test } from 'bun:test'
import { mkdirSync, mkdtempSync, realpathSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import {
  isGeneratedInventoryEntry,
  repositoryDirectory,
  selectBuildCommand,
  type InventoryEntry,
} from './library-inputs'

function file(name: string): InventoryEntry {
  return {
    name,
    isFile: () => true,
    isDirectory: () => false,
    isSymbolicLink: () => false,
  }
}

function withFolder(run: (folder: string) => void) {
  const folder = realpathSync.native(mkdtempSync(join(tmpdir(), 'library-inputs-')))
  try {
    run(folder)
  } finally {
    rmSync(folder, { recursive: true, force: true })
  }
}

test('a directory below the repository reads in its `/` form on Windows as on POSIX', () => {
  expect(repositoryDirectory('packages\\peachsim')).toEqual({
    path: 'packages/peachsim',
    portable: true,
  })
  expect(repositoryDirectory('packages/peachsim')).toEqual({
    path: 'packages/peachsim',
    portable: true,
  })
  expect(repositoryDirectory('')).toEqual({ path: '', portable: true })
})

test('a Windows directory outside the checkout or in a dependency tree is not portable', () => {
  expect(repositoryDirectory('..').portable).toBe(false)
  expect(repositoryDirectory('..\\other\\checkout').portable).toBe(false)
  expect(repositoryDirectory('packages\\one\\node_modules\\react').portable).toBe(false)
  expect(repositoryDirectory('..packages\\peachsim').portable).toBe(true)
})

test('a package’s generated outputs leave its inventory from a Windows path', () => {
  const { path } = repositoryDirectory('packages\\peachsim')
  expect(isGeneratedInventoryEntry(path, false, file('runtime-companion.json'))).toBe(
    true,
  )
  expect(isGeneratedInventoryEntry(path, false, file('node-runtime.json.42.tmp'))).toBe(
    true,
  )
  expect(isGeneratedInventoryEntry(path, false, file('package.json'))).toBe(false)
  const scripts = repositoryDirectory('packages\\peach-engine\\scripts').path
  expect(isGeneratedInventoryEntry(scripts, false, file('site-seed.h'))).toBe(true)
})

test('a bare command on Windows is the PATH file its PATHEXT suffix names', () => {
  withFolder((folder) => {
    const bin = join(folder, 'bin')
    mkdirSync(bin)
    writeFileSync(join(bin, 'tool.cmd'), '')
    writeFileSync(join(bin, 'tool'), '')
    expect(selectBuildCommand('tool', folder, bin, 'win32', '.COM;.EXE;.CMD')).toBe(
      join(bin, 'tool.cmd'),
    )
    expect(selectBuildCommand('tool.cmd', folder, bin, 'win32', '.COM;.EXE;.CMD')).toBe(
      join(bin, 'tool.cmd'),
    )
    expect(() => selectBuildCommand('tool', folder, bin, 'win32', '.EXE')).toThrow(
      'build command is unavailable: tool',
    )
  })
})

test('a Windows command path is resolved from the working folder, never searched', () => {
  withFolder((folder) => {
    const bin = join(folder, 'bin')
    const elsewhere = join(folder, 'elsewhere')
    mkdirSync(bin)
    mkdirSync(elsewhere)
    writeFileSync(join(bin, 'tool.exe'), '')
    expect(selectBuildCommand('bin\\tool.exe', folder, elsewhere, 'win32', '.EXE')).toBe(
      join(bin, 'tool.exe'),
    )
    expect(selectBuildCommand('bin\\tool', folder, elsewhere, 'win32', '.EXE')).toBe(
      join(bin, 'tool.exe'),
    )
  })
})

test('selecting a command is the same on every call and leaves the folder as it was', () => {
  withFolder((folder) => {
    writeFileSync(join(folder, 'tool.exe'), '')
    const first = selectBuildCommand('tool', folder, folder, 'win32', '.EXE')
    expect(selectBuildCommand('tool', folder, folder, 'win32', '.EXE')).toBe(first)
  })
})
