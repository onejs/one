import { posix } from 'node:path'
import { type BunCompiler, hostBunCompiler } from '../closure/bun-compiler'
import { wslMountRoot, wslPath } from './wsl'
import type { AndroidCompilerHost } from '@one/native-engine/native-hosts'

// Linux x86_64 runs the x86_64 Android Bun natively through the bionic loader, with the
// library path scoped to that one command, and the arm64 one under user-mode qemu; the
// paths are the Linux system's own
export function androidCompilerCommand(
  sysroot: string,
  bun: string,
  emulator: string | undefined,
): [string, ...string[]] {
  return emulator
    ? // a third faster than qemu's default, which emulates every newer extension
      [emulator, '-cpu', 'cortex-a76', '-L', sysroot, bun]
    : [
        '/usr/bin/env',
        'LD_LIBRARY_PATH=' + posix.join(sysroot, 'system/lib64'),
        posix.join(sysroot, 'system/bin/linker64'),
        bun,
      ]
}

type CompilerFiles = {
  readonly linuxVM: string
  readonly kernel: string
  readonly sysroot: string
  readonly bun: string
  readonly emulator: string | undefined
}

// the macOS VM shares each host directory at its own path, and WSL mounts each drive
// under its own root, so the compiler reads and writes the host's files in place
export function androidCompiler(
  host: AndroidCompilerHost,
  { linuxVM, kernel, sysroot, bun, emulator }: CompilerFiles,
  mountRoot: () => string = wslMountRoot,
): BunCompiler {
  switch (host) {
    case 'linux':
      return hostBunCompiler(androidCompilerCommand(sysroot, bun, emulator))
    case 'linux-vm':
      return hostBunCompiler([linuxVM, kernel, sysroot, bun])
    case 'wsl': {
      const root = mountRoot()
      const path = (hostPath: string) => wslPath(hostPath, root)
      return {
        command: [
          'wsl.exe',
          '--exec',
          ...androidCompilerCommand(path(sysroot), path(bun), emulator && path(emulator)),
        ],
        path,
        // WSL hands a Linux program only the Windows variables WSLENV names
        // (https://learn.microsoft.com/windows/wsl/filesystems#share-environment-variables-between-windows-and-wsl-with-wslenv)
        environment: (environment, variables) => ({
          ...environment,
          ...variables,
          WSLENV: [environment.WSLENV, ...Object.keys(variables)]
            .filter(Boolean)
            .join(':'),
        }),
      }
    }
    default: {
      const unknown: never = host
      throw new Error(`no Android compiler runs on a ${String(unknown)} host`)
    }
  }
}
