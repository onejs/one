import { execFileSync } from 'node:child_process'

export function activeXcodeDeveloperDir() {
  return execFileSync('xcode-select', ['-p'], {
    encoding: 'utf8',
    windowsHide: true,
  }).trim()
}

export function xcodeUiEnv(developerDir = activeXcodeDeveloperDir()): NodeJS.ProcessEnv {
  return { ...process.env, DEVELOPER_DIR: developerDir }
}
