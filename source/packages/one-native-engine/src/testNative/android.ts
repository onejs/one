import { randomUUID } from 'node:crypto'
import { resolve } from 'node:path'
import { framePerformance } from '../../../one-v3/src/testing/performance'
import { androidDevTools, androidSdkLocation } from '../androidSdk'
import { recorder } from './recorder'
import { command, fetchStubScript, whenSettled } from './transport'
import type { OpenOptions } from '../../../one-v3/src/testing/types'
import type { NativeApp, NativeOptions, TestNode } from './transport'

function androidRole(type: string, clickable: boolean) {
  switch (type.split('.').at(-1)) {
    case 'Button':
    case 'ImageButton':
      return 'button'
    case 'CheckBox':
      return 'checkbox'
    case 'RadioButton':
      return 'radio'
    case 'EditText':
      return 'textbox'
    case 'Spinner':
      return 'combobox'
    case 'Switch':
      return 'switch'
    case 'SeekBar':
      return 'slider'
    case 'ImageView':
      return 'img'
    case 'TextView':
      return clickable ? 'button' : 'text'
    default:
      return clickable ? 'button' : 'generic'
  }
}

function xmlText(value: string): string {
  const entities = new Map([
    ['amp', '&'],
    ['lt', '<'],
    ['gt', '>'],
    ['quot', '"'],
    ['apos', "'"],
  ])
  return value.replace(
    /&(#x[\da-f]+|#\d+|amp|lt|gt|quot|apos);/gi,
    (_, token: string) => {
      if (!token.startsWith('#')) return entities.get(token) ?? ''
      const code = token.startsWith('#x')
        ? Number.parseInt(token.slice(2), 16)
        : Number(token.slice(1))
      return code <= 0x10ffff ? String.fromCodePoint(code) : ''
    },
  )
}

function androidNodes(xml: string, bundleId: string) {
  if (!xml.includes('<hierarchy'))
    throw new Error('Android did not return an accessibility tree')
  const nodes: TestNode[] = []
  // the elements around the current one, undefined for one the test cannot see
  const around: (TestNode | undefined)[] = []
  for (const [tag, source] of xml.matchAll(/<node\s+([^>]+)>|<\/node>/g)) {
    if (source === undefined) {
      around.pop()
      continue
    }
    const depth = around.push(undefined) - 1
    if (tag.endsWith('/>')) around.pop()
    const attributes = new Map(
      [...source.matchAll(/([\w-]+)="([^"]*)"/g)].map(([, key, value]) => [
        key,
        xmlText(value),
      ]),
    )
    if (attributes.get('package') !== bundleId) continue
    const bounds = /\[(-?\d+),(-?\d+)\]\[(-?\d+),(-?\d+)\]/.exec(
      attributes.get('bounds') ?? '',
    )
    if (!bounds) continue
    const [, x, y, right, bottom] = bounds.map(Number)
    const text = attributes.get('text') ?? ''
    const name = attributes.get('content-desc') || text
    const resource = attributes.get('resource-id')
    const node: TestNode = {
      id: resource?.split(':id/').at(-1),
      role: androidRole(
        attributes.get('class') ?? '',
        attributes.get('clickable') === 'true',
      ),
      name,
      text: text || name,
      x,
      y,
      width: right - x,
      height: bottom - y,
    }
    nodes.push(node)
    if (node.text)
      for (const container of around.slice(0, depth)) {
        if (!container) continue
        // a heading or button repeats its words as a label. text belongs to the innermost element
        if (container.text === node.text) container.text = ''
        if (!container.text)
          container.content = [container.content, node.text].filter(Boolean).join('\n')
      }
    if (around.length > depth) around[depth] = node
  }
  return nodes
}

function frameStats(source: string) {
  const frames = new Map<number, number>()
  for (const region of source.split('---PROFILEDATA---').filter((_, n) => n % 2)) {
    const [header, ...rows] = region.trim().split('\n')
    const columns = header.trim().split(',')
    const vsync = columns.indexOf('IntendedVsync')
    const interval = columns.indexOf('FrameInterval')
    if (vsync < 0 || interval < 0) continue
    for (const row of rows) {
      const values = row.trim().split(',').map(Number)
      if (
        values[0] !== 0 ||
        !(values[vsync] > 0 && values[interval] > 0 && values[interval] < 100_000_000)
      )
        continue
      frames.set(values[vsync] / 1e6, values[interval] / 1e6)
    }
  }
  return [...frames].sort(([a], [b]) => a - b)
}

// MotionEvent's actions
const touchActions = { down: 0, up: 1, move: 2, cancel: 3 }

const shellQuote = (part: string) => "'" + part.replaceAll("'", "'\\''") + "'"

export async function androidTarget(
  config: NativeOptions,
  executable = Bun.which('adb', { PATH: process.env.PATH }) ??
    Bun.which(androidDevTools(androidSdkLocation()).adb),
) {
  const { device, bundleId } = config
  if (!device) throw new Error('The Android target requires --device <ADB serial>')
  if (!bundleId || !/^[a-zA-Z0-9_]+(?:\.[a-zA-Z0-9_]+)+$/.test(bundleId))
    throw new Error('The Android target requires --bundle-id <application ID>')
  if (!executable)
    throw new Error('Install Android SDK Platform-Tools or put adb on PATH')
  const adb = (...args: string[]) => command(executable, ['-s', device, ...args])
  const shell = (...args: string[]) => adb('shell', args.map(shellQuote).join(' '))
  // screencap and screenrecord write to the device, which hands the file over
  const pull = async (from: string, file: string) => {
    try {
      await adb('pull', from, file)
    } finally {
      await shell('rm', '-f', from)
    }
  }
  const temporary = (extension: string) =>
    `/data/local/tmp/one-test-${randomUUID()}.${extension}`
  if (config.app) await adb('install', '-r', resolve(config.app))
  const component = (
    await shell('cmd', 'package', 'resolve-activity', '--brief', bundleId)
  )
    .split('\n')
    .at(-1)
  if (!component?.startsWith(bundleId + '/'))
    throw new Error(`Android cannot launch ${bundleId}`)
  return async (options: OpenOptions): Promise<NativeApp> => {
    const path = options.path ?? '/'
    if (path !== '/' && !config.scheme) throw new Error('Native paths require --scheme')
    const prior = options.appearance
      ? /^Night mode: (auto|yes|no|custom)$/.exec(
          await shell('cmd', 'uimode', 'night'),
        )?.[1]
      : undefined
    if (options.appearance && !prior)
      throw new Error('Could not read the Android appearance')
    if (options.appearance)
      await shell('cmd', 'uimode', 'night', options.appearance === 'dark' ? 'yes' : 'no')
    const close = async () => {
      try {
        await shell('am', 'force-stop', bundleId)
      } finally {
        if (prior) await shell('cmd', 'uimode', 'night', prior)
      }
    }
    try {
      await shell('am', 'force-stop', bundleId)
      const script = options.fetch
        ? ['--es', 'one.test.script', fetchStubScript(options.fetch)]
        : []
      const launch =
        path === '/'
          ? await shell('am', 'start', '-W', '-n', component, ...script)
          : await shell(
              'am',
              'start',
              '-W',
              '-a',
              'android.intent.action.VIEW',
              '-d',
              `${config.scheme}://${path}`,
              '-p',
              bundleId,
              ...script,
            )
      if (!/^Status: ok\s*$/m.test(launch))
        throw new Error(`Android launch failed: ${launch}`)
      const report = () => shell('dumpsys', 'activity', bundleId, 'one-unsettled')
      if (options.fetch && !(await report()).includes('one-ran-script: true'))
        throw new Error(
          `${bundleId} cannot take fetch responses. Build it with this version of One and without --signing-key`,
        )
      const hierarchy = temporary('xml')
      const snapshot = async () => {
        const xml = await shell(
          'sh',
          '-c',
          'trap \'rm -f "$1"\' EXIT; info=$(uiautomator dump "$1" 2>&1); if [ ! -s "$1" ]; then printf "%s\\n" "$info" >&2; exit 1; fi; cat "$1"',
          'one-test',
          hierarchy,
        )
        return androidNodes(xml, bundleId)
      }
      const initial = await snapshot()
      if (!initial.length) throw new Error(`Android could not see ${bundleId}`)
      if (config.fps) await shell('dumpsys', 'gfxinfo', bundleId, 'reset')
      const tap = async (node: TestNode) => {
        await shell(
          'input',
          'tap',
          String(Math.round(node.x + node.width / 2)),
          String(Math.round(node.y + node.height / 2)),
        )
      }
      const answer = (found: RegExpExecArray | null) => {
        if (!found)
          throw new Error(
            `${bundleId} does not answer one test. Build it with this version of One`,
          )
        return found[1].trim()
      }
      // uiautomator and the input system measure in screen pixels, and tests in the page's
      const density = async () =>
        Number(answer(/^\s*one-density: (.*)$/m.exec(await report())))
      return {
        snapshot,
        interactions: {
          async touch(samples) {
            const scale = await density()
            const steps = samples.map(({ phase, atMs, x, y }) =>
              [touchActions[phase], Math.round(atMs), x * scale, y * scale].join(),
            )
            await command(
              executable,
              [
                '-s',
                device,
                'shell',
                `CLASSPATH=$(pm path ${bundleId} | head -n 1 | cut -d: -f2) app_process / dev.peach.core.PeachTestInput '${steps.join(';')}'`,
              ],
              undefined,
              undefined,
              30_000 + samples[samples.length - 1].atMs,
            )
          },
        },
        async viewportBounds({ x, y, width, height }) {
          const scale = await density()
          return {
            x: x / scale,
            y: y / scale,
            width: width / scale,
            height: height / scale,
          }
        },
        tap,
        close,
        settle: (timeoutMs) =>
          whenSettled(
            async () => answer(/^\s*one-unsettled: ?(.*)$/m.exec(await report())),
            timeoutMs,
          ),
        async screenshot(file) {
          const image = temporary('png')
          await shell('screencap', '-p', image)
          await pull(image, file)
        },
        async record(file) {
          const video = temporary('mp4')
          const stop = await recorder(
            [
              executable,
              '-s',
              device,
              'shell',
              `echo "pid $$"; exec screenrecord --verbose ${video}`,
            ],
            {
              // --verbose reports the encoder before the first frame
              started: (log) => /Content area|encoder/i.test(log),
              stop: (_, log) => shell('kill', '-INT', /^pid (\d+)/m.exec(log)?.[1] ?? ''),
            },
          )
          return async () => {
            await stop()
            await pull(video, file)
          }
        },
        async fill(node, text) {
          await tap(node)
          await shell('input', 'keycombination', '113', '29')
          await shell('input', 'keyevent', '67')
          if (text) await shell('input', 'text', text.replaceAll(' ', '%s'))
        },
        performance: config.fps
          ? async () => {
              const stats = frameStats(
                await shell('dumpsys', 'gfxinfo', bundleId, 'framestats'),
              )
              await shell('pidof', bundleId)
              const cpu = await shell('dumpsys', 'cpuinfo')
              if (!/^CPU usage from /m.test(cpu) || !/^\s*[\d.]+% TOTAL:/m.test(cpu))
                throw new Error('Android did not return a CPU sample')
              const process = cpu
                .split('\n')
                .find((line) => line.includes('/' + bundleId + ':'))
              // processcputracker omits processes with no cpu time in the sample.
              const cpuPct = Number(/^\s*([\d.]+)%/.exec(process ?? '')?.[1] ?? 0)
              const intervals = stats
                .slice(1)
                .map(([time], index) => time - stats[index][0])
              const rates = stats.map(([, rate]) => rate).sort((a, b) => a - b)
              const elapsed = (stats.at(-1)?.[0] ?? 0) - (stats[0]?.[0] ?? 0)
              return framePerformance(
                intervals,
                rates[Math.floor(rates.length / 2)],
                (cpuPct * elapsed) / 100,
                elapsed,
              )
            }
          : undefined,
      }
    } catch (error) {
      await close()
      throw error
    }
  }
}
