import { execFileSync } from 'node:child_process'

export function activeXcodeDeveloperDir() {
  return execFileSync('xcode-select', ['-p'], { encoding: 'utf8' }).trim()
}

export function xcodeUiEnv(developerDir = activeXcodeDeveloperDir()): NodeJS.ProcessEnv {
  return { ...process.env, DEVELOPER_DIR: developerDir }
}
