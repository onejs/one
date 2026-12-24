#!/usr/bin/env node
// the npm package's `one` command, which npm starts the same way on every platform.
// it only starts the installed One
import { spawn } from 'node:child_process'
import { accessSync, constants } from 'node:fs'
import { homedir } from 'node:os'
import { join } from 'node:path'

const windows = process.platform === 'win32'
const cli = join(
  process.env.ONE_CLI_PREFIX || join(homedir(), '.local'),
  'bin',
  windows ? 'one.exe' : 'one',
)
try {
  accessSync(cli, constants.X_OK)
} catch {
  console.error(`One CLI not found at ${cli}. Install it with:`)
  console.error(
    windows
      ? '  irm https://onestack.dev/install.ps1 | iex'
      : '  curl -fsSL https://onestack.dev/install.sh | sh',
  )
  process.exit(1)
}
const args = process.argv.slice(2)
delete process.env.BUN_BE_BUN
// newer nodes hand this process over to One, except on windows
if (!windows && process.execve) process.execve(cli, [cli, ...args], process.env)

const one = spawn(cli, args, { stdio: 'inherit' })
// a terminal sends ctrl-c to One as well, and a second one would cut its shutdown short
process.on('SIGINT', () => {})
for (const signal of ['SIGTERM', 'SIGHUP']) process.on(signal, () => one.kill(signal))
one.on('exit', (code, signal) => {
  if (!signal) process.exit(code)
  process.removeAllListeners(signal)
  process.kill(process.pid, signal)
})
