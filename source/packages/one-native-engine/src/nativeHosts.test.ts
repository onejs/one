import { expect, test } from 'bun:test'
import {
  requireAndroidCompilerHost,
  requireLinuxReleaseHost,
  requireWindowsReleaseHost,
} from './nativeHosts'

test('each host runs the Linux Android compiler its own way', () => {
  expect(requireAndroidCompilerHost(['linux', 'x64'])).toBe('linux')
  expect(requireAndroidCompilerHost(['darwin', 'arm64'])).toBe('linux-vm')
  expect(requireAndroidCompilerHost(['win32', 'x64'])).toBe('wsl')
})

test('a host that cannot run the Android compiler names the hosts that can', () => {
  for (const host of [
    ['darwin', 'x64'],
    ['linux', 'arm64'],
    ['win32', 'arm64'],
    ['freebsd', 'x64'],
  ] as const)
    expect(() => requireAndroidCompilerHost(host)).toThrow('Windows x64 with WSL 2')
})

test('Linux and Windows release builds each need their own x86_64 host', () => {
  expect(() => requireLinuxReleaseHost(['linux', 'x64'])).not.toThrow()
  expect(() => requireLinuxReleaseHost(['win32', 'x64'])).toThrow('Linux x86_64')
  expect(() => requireWindowsReleaseHost(['win32', 'x64'])).not.toThrow()
  expect(() => requireWindowsReleaseHost(['win32', 'arm64'])).toThrow('Windows x64')
})
