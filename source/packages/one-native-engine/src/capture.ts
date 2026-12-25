import { mkdir, readFile, rm } from 'node:fs/promises'
import { join, resolve } from 'node:path'

type CaptureOptions = {
  root: string
  path?: string
  target?: string
  duration?: string
  url?: string
  app?: string
  device?: string
  bundleId?: string
  scheme?: string
}

export type Capture = {
  path: string
  target: 'web' | 'ios'
  screenshot: string
  width: number
  height: number
  recording?: string
  duration?: number
}

export async function captureRoute(options: CaptureOptions): Promise<Capture> {
  const target = options.target ?? 'web'
  if (target !== 'web' && target !== 'ios')
    throw new Error(`one capture supports the web and ios targets (got ${target})`)
  const path = options.path ?? '/'
  if (!path.startsWith('/') || path.startsWith('//'))
    throw new Error('The capture path must start with a single /')
  const duration = options.duration === undefined ? undefined : Number(options.duration)
  if (duration !== undefined && !(duration > 0 && duration <= 60))
    throw new Error('--duration must be more than 0 and at most 60 seconds')
  const directory = join(options.root, '.one/captures')
  await mkdir(directory, { recursive: true })
  const name = `${path.replace(/[^a-z\d]+/gi, '-').replace(/^-|-$/g, '') || 'index'}-${target}-${Date.now()}`
  const screenshot = join(directory, name + '.png')
  let recording: string | undefined

  if (target === 'web') {
    if (duration !== undefined) throw new Error('--duration requires the ios target')
    if (options.app || options.device || options.bundleId || options.scheme)
      throw new Error('Native app options require the ios target')
    const { prepareWeb } = await import('./testWebDriver')
    const suite = await prepareWeb(options.root, false, options.url)
    try {
      const app = await suite.open({ path })
      try {
        const { data } = await app.cdp.send<{ data: string }>('Page.captureScreenshot', {
          format: 'png',
        })
        await Bun.write(screenshot, Buffer.from(data, 'base64'))
      } finally {
        await app.close()
      }
    } finally {
      await suite.close()
    }
  } else {
    if (options.url) throw new Error('--url requires the web target')
    const device = options.device
    if (!device) throw new Error('The ios target requires --device <simulator UDID>')
    const { prepareNative } = await import('./testNative/driver')
    const { command } = await import('./testNative/transport')
    const suite = await prepareNative('ios', {
      ...options,
      app: options.app ? resolve(options.root, options.app) : undefined,
    })
    try {
      const app = await suite.open({ path })
      try {
        if (duration !== undefined) {
          recording = join(directory, name + '.mp4')
          await recordSimulator(device, recording, duration)
        }
        await command('xcrun', [
          'simctl',
          'io',
          device,
          'screenshot',
          '--type=png',
          screenshot,
        ])
      } finally {
        await app.close()
      }
    } finally {
      await suite.close()
    }
  }

  const png = await readFile(screenshot)
  return {
    path,
    target,
    screenshot,
    width: png.readUInt32BE(16),
    height: png.readUInt32BE(20),
    ...(recording ? { recording, duration } : {}),
  }
}

async function recordSimulator(device: string, file: string, seconds: number) {
  const recorder = Bun.spawn(
    ['xcrun', 'simctl', 'io', device, 'recordVideo', '--codec=h264', '--force', file],
    { stdout: 'ignore', stderr: 'pipe', windowsHide: true },
  )
  const started = Promise.withResolvers<void>()
  let log = ''
  const drained = (async () => {
    const decoder = new TextDecoder()
    for await (const chunk of recorder.stderr) {
      log += decoder.decode(chunk, { stream: true })
      if (log.includes('Recording started')) started.resolve()
    }
  })()
  const waitWithTimeout = async <T>(
    promise: Promise<T>,
    ms: number,
  ): Promise<T | 'timeout'> => {
    let timer: ReturnType<typeof setTimeout> | undefined
    try {
      return await Promise.race([
        promise,
        new Promise<'timeout'>((done) => {
          timer = setTimeout(() => done('timeout'), ms)
        }),
      ])
    } finally {
      if (timer) clearTimeout(timer)
    }
  }
  const forceStop = async () => {
    recorder.kill('SIGKILL')
    await waitWithTimeout(recorder.exited, 5_000)
  }
  try {
    const startResult = await waitWithTimeout(
      Promise.race([started.promise, recorder.exited]),
      15_000,
    )
    if (startResult === 'timeout') {
      await forceStop()
      throw new Error(`simctl recordVideo timed out starting: ${log}`)
    }
    if (!log.includes('Recording started')) {
      await drained
      throw new Error(`simctl recordVideo failed: ${log}`)
    }
    const earlyExit = await waitWithTimeout(recorder.exited, seconds * 1000)
    if (earlyExit !== 'timeout') {
      await drained
      throw new Error(`simctl recordVideo exited early (${earlyExit}): ${log}`)
    }
    recorder.kill('SIGINT')
    const status = await waitWithTimeout(recorder.exited, 15_000)
    if (status === 'timeout') {
      await forceStop()
      throw new Error(`simctl recordVideo timed out stopping: ${log}`)
    }
    await drained
    if (status !== 0) throw new Error(`simctl recordVideo failed: ${log}`)
  } catch (error) {
    await rm(file, { force: true }).catch(() => {})
    throw error
  }
}

export async function captureCommand(options: CaptureOptions & { json?: boolean }) {
  const capture = await captureRoute(options)
  if (options.json) console.log(JSON.stringify(capture, null, 2))
  else {
    console.log(`${capture.screenshot} (${capture.width}x${capture.height})`)
    if (capture.recording) console.log(`${capture.recording} (${capture.duration}s)`)
  }
  return 0
}
