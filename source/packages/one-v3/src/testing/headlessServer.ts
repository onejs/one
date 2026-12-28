import { createRequire } from 'node:module'
import { dirname, join } from 'node:path'
import { setTimeout as sleep } from 'node:timers/promises'
import { compileFunction } from 'node:vm'
import { PNG } from 'pngjs'
import { createElement, Fragment, type ReactNode } from 'react'
import { installWebRuntime } from '../../../one-native-engine/src/nativeRelease'
import { clientInternals, getInternals } from '../react-runtime/reactBridge'
import { virtualClock } from './clock'
import { headlessStubs, installGlobals } from './stubs'
import type { HeadlessMount, mountHeadless } from './headlessRuntime'

export { Root, createApp, type CreateHeadlessAppProps } from './headless'

// app components can import React directly while one/ui uses the copy inside One
function attachHooks(peer: Record<string, unknown> | undefined) {
  const owner = getInternals()
  const original = Object.getOwnPropertyDescriptors(owner)
  const other =
    peer && peer !== owner ? Object.getOwnPropertyDescriptors(peer) : undefined
  if (peer && other) {
    for (const key of ['H', 'S', 'T'] as const) {
      Object.defineProperty(peer, key, {
        configurable: true,
        get: () => owner[key],
        set: (value) => {
          owner[key] = value
        },
      })
    }
  }
  return () => {
    if (peer && other) Object.defineProperties(peer, other)
    Object.defineProperties(owner, original)
  }
}
async function appReact() {
  const path = await Bun.resolve('react', dirname(Bun.main)).catch((error) => {
    if (error.code !== 'ERR_MODULE_NOT_FOUND') throw error
  })
  return path ? require.cache[path]?.exports?.[clientInternals] : undefined
}

async function prepareRenderer() {
  const dir = await installWebRuntime(
    new URL('.', import.meta.resolve('one/package.json')),
    'headless',
  )
  const file = join(dir, 'headless.cjs')
  const [source, wasm, font] = await Promise.all([
    Bun.file(file).text(),
    Bun.file(join(dir, 'abi.wasm'))
      .arrayBuffer()
      .then((bytes) => WebAssembly.compile(bytes)),
    Bun.file(join(dir, 'font.ttf')).bytes(),
  ])
  const compile = compileFunction(source, ['module', 'exports', 'require'], {
    filename: file,
  })
  const own = createRequire(import.meta.url)
  return {
    wasm,
    font,
    instantiate() {
      const target: { exports: { mountHeadless?: typeof mountHeadless } } = {
        exports: {},
      }
      compile(target, target.exports, own)
      if (!target.exports.mountHeadless) throw new Error('Missing One headless renderer')
      return target.exports.mountHeadless
    },
  }
}

let resources: ReturnType<typeof prepareRenderer> | undefined
let drawing = Promise.resolve()

async function stylesheets() {
  const entrypoints = Object.keys(require.cache).filter((file) => file.endsWith('.css'))
  if (!entrypoints.length) return ''
  const { outputs } = await Bun.build({
    entrypoints,
    target: 'browser',
    naming: { entry: '[hash].[ext]', asset: '[hash].[ext]' },
  })
  let css = (
    await Promise.all(
      outputs.filter((f) => f.loader === 'css').map((file) => file.text()),
    )
  ).join('\n')
  for (const file of outputs) {
    if (file.loader === 'css') continue
    const data = Buffer.from(await file.arrayBuffer()).toString('base64')
    css = css.replaceAll(
      'url("' + file.path + '")',
      'url("data:' + file.type + ';base64,' + data + '")',
    )
  }
  return css
}

async function localImage(url: string) {
  if (/^\w+:\/\//.test(url) && !url.startsWith('file://'))
    throw new Error('Expected a local image')
  const file = url.startsWith('data:')
    ? await (await fetch(url)).blob()
    : Bun.file(url.startsWith('file:') ? new URL(url) : url)
  const bytes = await file.bytes()
  if (file.type.split(';', 1)[0] === 'image/svg+xml') return bytes
  return PNG.sync.read(
    file.type === 'image/png'
      ? Buffer.from(bytes)
      : await new Bun.Image(bytes).png({ compressionLevel: 0 }).buffer(),
  )
}

/**
 * Render one frame in Bun after imported CSS, fonts and local images load.
 * Width and height are logical pixels. Output dimensions include the scale.
 * Each top-down row holds width × 4 bytes of straight-alpha sRGB (red, green, blue, alpha).
 * The timeout includes setup and any wait for another frame to finish.
 */
export async function renderToPixels(
  element: ReactNode,
  {
    width,
    height,
    scale = 1,
    timeoutMs = 5000,
  }: { width: number; height: number; scale?: number; timeoutMs?: number },
): Promise<{ width: number; height: number; rgba: Uint8Array }> {
  const w = Math.round(width * scale),
    h = Math.round(height * scale)
  if (
    ![width, height, scale, timeoutMs].every((n) => Number.isFinite(n) && n > 0) ||
    !w ||
    !h ||
    w * h * 4 > 0xffffffff
  )
    throw new RangeError(
      'renderToPixels needs positive width, height, scale and timeoutMs and a frame that fits in WASM memory',
    )
  const now = performance.now.bind(performance)
  const timeout = new Error(`renderToPixels timed out after ${timeoutMs}ms`)
  const deadline = now() + timeoutMs
  const lifetime = new AbortController()
  const expired = sleep(timeoutMs, undefined, { signal: lifetime.signal }).then(() => {
    throw timeout
  })
  const wait = <T>(promise: Promise<T>) => Promise.race([expired, promise])
  // only one root can borrow the process's DOM globals at a time
  const previous = drawing
  const done = Promise.withResolvers<void>()
  drawing = previous.then(() => done.promise)
  try {
    await wait(previous)
    const [{ wasm, font, instantiate }, css, peer] = await wait(
      Promise.all([
        (resources ??= prepareRenderer().catch((error) => {
          resources = undefined
          throw error
        })),
        stylesheets(),
        appReact(),
      ]),
    )
    if (now() >= deadline) throw timeout
    const clock = virtualClock()
    const options = { width, height }
    const { storage } = headlessStubs(options, new Map())
    const globals = installGlobals()
    const restoreHooks = attachHooks(peer)
    let mounted!: HeadlessMount
    let closed = false
    const images: Promise<void>[] = []
    try {
      globals.set({
        window: globalThis,
        requestAnimationFrame: clock.globals.requestAnimationFrame,
        cancelAnimationFrame: clock.globals.cancelAnimationFrame,
      })
      const driver = await instantiate()(
        {
          wasm,
          font,
          options,
          scale,
          storage,
          clock,
          wallNow: now,
          loadImage(resource, url) {
            const task = localImage(url)
              .then((image) => {
                if (closed) return
                const { core } = mounted
                if (image instanceof Uint8Array) core.imageBytes(resource, image)
                else if (
                  core.imagePixels(resource, image.width, image.height, image.data)
                )
                  throw new Error('could not register image pixels')
              })
              .catch((cause) => {
                throw new Error(`Could not load image ${url}`, { cause })
              })
            images.push(task)
            return task
          },
        },
        async (mount) => {
          mounted = mount
          mount.onClose(() => {
            closed = true
          })
          return css
            ? createElement(Fragment, null, createElement('style', null, css), element)
            : element
        },
      )
      try {
        const { core, surface } = mounted
        do {
          if (now() >= deadline) throw timeout
          await wait(Promise.all(images.splice(0)))
          await driver.clock.advance(1000 / 60)
          core.frame(surface, clock.now())
        } while (images.length)
        if (now() >= deadline) throw timeout
        const rgba = core.pixels(surface)
        if (rgba.length !== w * h * 4) throw new Error('Incomplete headless frame')
        return { width: w, height: h, rgba }
      } finally {
        await driver.close()
      }
    } finally {
      restoreHooks()
      globals.restore()
    }
  } finally {
    done.resolve()
    lifetime.abort()
  }
}
