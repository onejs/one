type Host = readonly [platform: NodeJS.Platform, arch: NodeJS.Architecture]

const currentHost: Host = [process.platform, process.arch]

export function requireLinuxReleaseHost([platform, arch]: Host = currentHost) {
  if (platform !== 'linux' || arch !== 'x64')
    throw new Error('One Linux release builds require a Linux x86_64 host')
}

export function requireWindowsReleaseHost([platform, arch]: Host = currentHost) {
  if (platform !== 'win32' || arch !== 'x64')
    throw new Error('One Windows release builds require a Windows x64 host')
}

// the Android Bun writes an app's AoT image on Linux x86_64: natively there, in a Linux VM on
// Apple silicon, with Rosetta for x86_64, and through WSL 2 on Windows x64
export type AndroidCompilerHost = 'linux' | 'linux-vm' | 'wsl'

export function requireAndroidCompilerHost([
  platform,
  arch,
]: Host = currentHost): AndroidCompilerHost {
  if (platform === 'linux' && arch === 'x64') return 'linux'
  if (platform === 'darwin' && arch === 'arm64') return 'linux-vm'
  if (platform === 'win32' && arch === 'x64') return 'wsl'
  throw new Error(
    'One builds Android apps on Linux x86_64, an Apple silicon Mac, or Windows x64 with WSL 2',
  )
}
