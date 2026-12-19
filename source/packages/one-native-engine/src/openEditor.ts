import { type SpawnOptions, spawn } from 'node:child_process'
import { existsSync } from 'node:fs'
import { basename, resolve } from 'node:path'

type Started = {
  on(event: 'error', listener: (error: Error) => void): unknown
  on(event: 'close', listener: (code: number | null) => void): unknown
  kill(): unknown
}
type Start = (command: string, args: readonly string[], options: SpawnOptions) => Started

let terminal: Started | undefined

export function openEditor(file: string, configured?: string, start: Start = spawn) {
  const location = /^(.*?):(\d+)(?::(\d+))?$/.exec(file)
  const path = resolve(location?.[1] ?? file)
  if (!existsSync(path)) return
  const command = configured
    ? Array.from(
        configured.matchAll(/"([^"]*)"|'([^']*)'|([^\s"']+)/g),
        (part) => part[1] ?? part[2] ?? part[3],
      )
    : [
        process.env.LAUNCH_EDITOR ||
          process.env.VISUAL ||
          process.env.EDITOR ||
          ['code', 'cursor', 'zed', 'subl', 'idea', 'vim'].find((name) =>
            Bun.which(name),
          ) ||
          '',
      ]
  const [editor, ...args] = command
  if (!editor) return
  const name = basename(editor)
    .replace(/\.(?:exe|cmd|bat)$/i, '')
    .toLowerCase()
  const interactive = /^(?:vim|emacs|nano)$/.test(name)
  if (location) {
    const [, , line, column = '1'] = location
    const target = `${path}:${line}:${column}`
    if (/^(?:code|code-insiders|codium|vscodium|cursor|trae|antigravity)$/.test(name))
      args.push('-r', '-g', target)
    else if (/^(?:atom|subl|sublime|sublime_text|wstorm|charm|zed)$/.test(name))
      args.push(target)
    else if (
      /^(?:appcode|(?:clion|idea|phpstorm|pycharm|rubymine|webstorm|goland|rider)(?:64)?)$/.test(
        name,
      )
    )
      args.push('--line', line, '--column', column, path)
    else if (name === 'vim' || name === 'mvim')
      args.push(`+call cursor(${line}, ${column})`, path)
    else if (name === 'joe' || name === 'gvim') args.push(`+${line}`, path)
    else if (name === 'emacs' || name === 'emacsclient')
      args.push(`+${line}:${column}`, path)
    else if (/^(?:rmate|mate|mine)$/.test(name)) args.push('--line', line, path)
    else if (name === 'notepad++') args.push('-n' + line, '-c' + column, path)
    else if (process.env.LAUNCH_EDITOR) args.push(path, line, column)
    else args.push(path)
  } else args.push(path)

  if (interactive) terminal?.kill()
  // the editor starts for its own window, which windowsHide would start hidden on Windows: a
  // program started with SW_HIDE shows its first window that way
  const child = start(editor, args, { stdio: 'inherit', windowsHide: false })
  if (interactive) terminal = child
  child.on('error', (error) => console.error(`Could not open ${path}: ${error.message}`))
  child.on('close', (code) => {
    if (terminal === child) terminal = undefined
    if (code) console.error(`Could not open ${path}: editor exited with code ${code}`)
  })
}
