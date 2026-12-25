import { execFileSync } from 'node:child_process'
import { mkdtempSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { removeRetryingSync } from '@one/bundler/host-files'

// each argument quoted on a line it ends, a backslash escaping the next character: java drops a last "" no line end follows
// (https://docs.oracle.com/en/java/javase/21/docs/specs/man/java.html#java-command-line-argument-files, libjli/args.c readArgFile)
export function javaArgumentFile(args: readonly string[]) {
  return args
    .map((arg) => `"${arg.replaceAll('\\', '\\\\').replaceAll('"', '\\"')}"\n`)
    .join('')
}

// java and javac read their arguments from a file: a build's class and jar paths outgrow
// the 32,767 characters a Windows command line holds
export function runJava(tool: 'java' | 'javac', args: readonly string[]) {
  const directory = mkdtempSync(join(tmpdir(), 'one-java-'))
  try {
    const file = join(directory, 'arguments')
    writeFileSync(file, javaArgumentFile(args))
    execFileSync(tool, ['@' + file], { stdio: 'inherit', windowsHide: true })
  } finally {
    removeRetryingSync(directory, { recursive: true, force: true })
  }
}
