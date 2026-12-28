import { mkdir, readFile } from 'node:fs/promises'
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
        await app.screenshot(screenshot)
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
    const { recordSimulator } = await import('./testNative/recorder')
    const suite = await prepareNative('ios', {
      ...options,
      app: options.app ? resolve(options.root, options.app) : undefined,
    })
    try {
      const app = await suite.open({ path })
      try {
        if (duration !== undefined) {
          recording = join(directory, name + '.mp4')
          const stop = await recordSimulator(device, recording)
          await Bun.sleep(duration * 1000)
          await stop()
        }
        await app.screenshot?.(screenshot)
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

export async function captureCommand(options: CaptureOptions & { json?: boolean }) {
  const capture = await captureRoute(options)
  if (options.json) console.log(JSON.stringify(capture, null, 2))
  else {
    console.log(`${capture.screenshot} (${capture.width}x${capture.height})`)
    if (capture.recording) console.log(`${capture.recording} (${capture.duration}s)`)
  }
  return 0
}
