// Starts `one dev`, requests the iOS bundle, appends a line to vite.config.ts so Vite restarts its server, requests the
// bundle again, edits app/index.tsx and reads hooks.log, where vite.config.ts tags each call its native plugin's hooks
// get for app/index.tsx with an id drawn each time Vite loads the file.
// `one dev` listens on PORT (8765 when unset) and runs with FORCE_COLOR=0 and NO_COLOR=1, which keep the lines the steps
// wait for free of color codes, and with TEMP, TMP and TMPDIR set to the run's temporary folder. The verdict depends
// only on the lines hooks.log gains after the edit.
// Exits 1 while a hook of the config Vite loaded before the restart runs after the edit; 0 once only the new config's
// hooks run; 2 when a step before the check fails or the run ends another way.
import { spawn, spawnSync } from 'node:child_process'
import fs from 'node:fs'
import path from 'node:path'
import { pathToFileURL } from 'node:url'

const port = Number(process.env.PORT ?? 8765)
const bundleUrl = `http://localhost:${port}/index.bundle?platform=ios&dev=true`
const workspace = path.resolve('../../..')
const temporary = path.join(workspace, 'tmp')
fs.mkdirSync(temporary, { recursive: true })
const childEnvironment = {
  ...process.env,
  FORCE_COLOR: '0',
  NO_COLOR: '1',
  TEMP: temporary,
  TMP: temporary,
  TMPDIR: temporary,
}
const taskkill = path.join(process.env.SystemRoot ?? 'C:\\Windows', 'System32', 'taskkill.exe')

fs.writeFileSync('hooks.log', '')
let output = ''
let serverExited = false
const outputListeners = new Set()
const notify = () => {
  for (const listener of outputListeners) listener()
}

console.log(`$ bunx one dev --port ${port}`)
const server = spawn('bunx', ['one', 'dev', '--port', String(port)], {
  detached: process.platform !== 'win32',
  env: childEnvironment,
  stdio: ['ignore', 'pipe', 'pipe'],
})
const onOutput = (chunk) => {
  output += chunk
  notify()
}
server.stdout.setEncoding('utf8').on('data', onOutput)
server.stderr.setEncoding('utf8').on('data', onOutput)
server.on('error', (error) => {
  output += `\none dev could not start: ${error.message}\n`
  serverExited = true
  notify()
})
server.on('exit', () => {
  serverExited = true
  notify()
})

// Settles true once the dev server exits, and false once the bound passes first.
const serverExits = (seconds) =>
  new Promise((resolve) => {
    const signal = AbortSignal.timeout(seconds * 1000)
    const check = () => {
      if (serverExited) {
        outputListeners.delete(check)
        resolve(true)
      }
    }
    signal.addEventListener('abort', () => {
      outputListeners.delete(check)
      resolve(serverExited)
    })
    outputListeners.add(check)
    check()
  })

const stopServer = async () => {
  if (serverExited || server.pid === undefined) return
  if (process.platform === 'win32') {
    const stopped = spawnSync(taskkill, ['/pid', String(server.pid), '/T', '/F'], {
      env: childEnvironment,
      stdio: 'ignore',
    })
    // taskkill answers 128 for a process that has already ended.
    if (stopped.error !== undefined || (stopped.status !== 0 && stopped.status !== 128)) {
      throw new Error(`taskkill could not stop one dev: ${stopped.error?.message ?? `exit ${stopped.status}`}`)
    }
    return
  }
  process.kill(-server.pid, 'SIGTERM')
  await serverExits(10)
  try {
    process.kill(-server.pid, 'SIGKILL')
  } catch (error) {
    if (error.code !== 'ESRCH') throw error
  }
}

for (const signal of ['SIGINT', 'SIGTERM', 'SIGHUP', 'SIGQUIT', 'SIGBREAK']) {
  process.on(signal, () => {
    console.log(`the run ended on ${signal}`)
    stopServer().finally(() => process.exit(2))
  })
}

const escapedForPattern = (text) => text.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')
// The workspace as the dev server may print it: with either separator, or as a file URL.
const workspaceForms = [
  pathToFileURL(workspace).href,
  workspace
    .split(/[\\/]/)
    .map(escapedForPattern)
    .join('[\\\\/]'),
]
const devLog = () =>
  workspaceForms
    .reduce((text, form) => text.replace(new RegExp(form, 'gi'), '<workspace>'), output)
    .replace(/\x1b\[[0-9;]*m/g, '')
    .replace(/\r/g, '')

// Settles once the dev server's output matches, failing once it exits or the bound passes.
const outputMatches = (pattern, seconds) =>
  new Promise((resolve, reject) => {
    const signal = AbortSignal.timeout(seconds * 1000)
    const finish = (error) => {
      outputListeners.delete(check)
      signal.removeEventListener('abort', expire)
      if (error === undefined) resolve()
      else reject(error)
    }
    const expire = () => finish(new Error(`no line matching ${pattern} in ${seconds}s`))
    const check = () => {
      if (pattern.test(output)) finish()
      else if (serverExited) finish(new Error(`one dev exited before printing a line matching ${pattern}`))
    }
    signal.addEventListener('abort', expire)
    outputListeners.add(check)
    check()
  })

const hookLines = () => fs.readFileSync('hooks.log', 'utf8').split('\n').filter((line) => line !== '')

// Settles true once the lines hooks.log gained after `from` pass the test, and with the test's answer once the bound passes.
const hooksPass = (from, test, seconds) =>
  new Promise((resolve) => {
    const watcher = fs.watch('hooks.log', { signal: AbortSignal.timeout(seconds * 1000) })
    const check = () => {
      if (test(hookLines().slice(from))) {
        watcher.close()
        resolve(true)
      }
    }
    const settle = () => resolve(test(hookLines().slice(from)))
    watcher.on('change', check)
    watcher.on('close', settle)
    watcher.on('error', settle)
    check()
  })

const requestBundle = async () => {
  console.log(`GET ${bundleUrl}`)
  const response = await fetch(bundleUrl, { signal: AbortSignal.timeout(600_000) }).catch((error) => {
    throw new Error(`GET ${bundleUrl} did not answer: ${error.message}`)
  })
  const bundle = await response.text()
  console.log(`HTTP ${response.status}`)
  if (response.status !== 200) throw new Error(`the bundle request answered HTTP ${response.status}`)
  return bundle
}

const lastTransformBesides = (excluded) =>
  hookLines()
    .filter((line) => line.endsWith(' transform'))
    .map((line) => line.split(' ')[0])
    .filter((id) => id !== excluded)
    .at(-1)

const run = async () => {
  await outputMatches(new RegExp(`localhost:${port}`), 180)
  await requestBundle()
  const before = lastTransformBesides(undefined)
  if (before === undefined) throw new Error('the first bundle ran no native transform of app/index.tsx')
  console.log(`the first server's engine transformed app/index.tsx with the config loaded as ${before}`)

  console.log('append "// restart" to vite.config.ts')
  fs.appendFileSync('vite.config.ts', '// restart\n')
  await outputMatches(/server restarted/, 120)
  await requestBundle()
  const after = lastTransformBesides(before)
  if (after === undefined) throw new Error('the bundle after the restart ran no native transform of app/index.tsx')
  console.log(`the restarted server's engine transformed app/index.tsx with the config loaded as ${after}`)

  const editedFrom = hookLines().length
  console.log('replace repro-before with repro-after in app/index.tsx')
  fs.writeFileSync('app/index.tsx', fs.readFileSync('app/index.tsx', 'utf8').replace('repro-before', 'repro-after'))
  await hooksPass(editedFrom, (lines) => lines.includes(`${after} watchChange`), 60)
  const bundle = await requestBundle()
  if (!bundle.includes('repro-after')) throw new Error('the bundle after the edit does not hold the edit')
  await hooksPass(editedFrom, (lines) => lines.includes(`${after} transform`), 60)
  await hooksPass(editedFrom, (lines) => lines.some((line) => line.startsWith(`${before} `)), 20)

  console.log('hooks.log:')
  console.log(hookLines().join('\n'))
  const edited = hookLines().slice(editedFrom)
  const oldCalls = edited.filter((line) => line === `${before} transform` || line === `${before} watchChange`).length
  const newCalls = edited.filter((line) => line === `${after} transform`).length
  console.log(
    `after the edit: ${oldCalls} hook calls from the config loaded before the restart (${before}), ${newCalls} transform calls from the one loaded by it (${after})`,
  )
  if (oldCalls > 0) {
    console.log("the closed server's native engine still watches and runs the hooks of the config it was created with")
    return 1
  }
  if (newCalls > 0) {
    console.log("only the restarted server's native engine runs")
    return 0
  }
  console.log('the run ended another way')
  return 2
}

let verdict = 2
try {
  verdict = await run()
} catch (error) {
  console.log(devLog())
  console.log(error instanceof Error ? error.message : String(error))
}
await stopServer()
process.exit(verdict)
