import { randomUUID } from 'node:crypto'
import { resolve } from 'node:path'
import { framePerformance } from '../../../one-v3/src/testing/performance'
import { androidDevTools, androidSdkLocation } from '../androidSdk'
import { command } from './transport'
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
  for (const [, source] of xml.matchAll(/<node\s+([^>]+)>/g)) {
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
    nodes.push({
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
    })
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
      const launch =
        path === '/'
          ? await shell('am', 'start', '-W', '-n', component)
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
            )
      if (!/^Status: ok\s*$/m.test(launch))
        throw new Error(`Android launch failed: ${launch}`)
      const hierarchy = `/data/local/tmp/one-test-${randomUUID()}.xml`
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
      return {
        snapshot,
        tap,
        close,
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
