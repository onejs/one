// usage: bun packages/one-v3/src/migrate/tamaguiLayoutCli.ts <tamagui config module> --base <module> [--base-file <path>] [--write] <file...>
// reports what converts in each file, and rewrites the files with --write.
// --base names the app module the converted files import their base pieces
// from, and --base-file writes that module.
// the tables come from the app's own tamagui, so the mapping is tamagui's.
import { readFileSync, writeFileSync } from 'node:fs'
import { createRequire } from 'node:module'
import { resolve } from 'node:path'
import { pathToFileURL } from 'node:url'
import { parseArgs } from 'node:util'
import {
  layoutBaseModule,
  transformTamaguiLayout,
  type LayoutConfig,
  type StyleCompat,
} from './tamaguiLayout'
import { readTamaguiConfig } from './tamaguiTheme'

const { values: flags, positionals } = parseArgs({
  allowPositionals: true,
  options: {
    write: { type: 'boolean', default: false },
    base: { type: 'string' },
    'base-file': { type: 'string' },
  },
})
const { write, base } = flags
const [configPath, ...files] = positionals
if (!configPath || !base || (files.length === 0 && !flags['base-file'])) {
  throw new Error(
    'usage: tamaguiLayoutCli.ts <tamagui config module> --base <module> [--base-file <path>] [--write] <file...>',
  )
}
const configUrl = pathToFileURL(resolve(configPath)).href
const module: Record<string, unknown> = await import(configUrl)
const created = module.config ?? module.default
const config = readTamaguiConfig(created)
const helpers: Record<string, unknown> = await import(
  pathToFileURL(createRequire(configUrl).resolve('@tamagui/helpers')).href
)

const record = (value: unknown): Record<string, unknown> =>
  typeof value === 'object' && value !== null
    ? Object.fromEntries(Object.entries(value))
    : {}
const names = Array.isArray(helpers.tokenCategoryNames)
  ? helpers.tokenCategoryNames.map(String)
  : []
const codes = record(helpers.propToTokenCategoryCode)
const settings = record(record(created).settings)
const compat = settings.styleCompat
const fontName = config.defaultFont ?? 'body'
const font = config.fontsParsed[fontName] ?? {}
const family = font.family
const scales: LayoutConfig['font']['scales'] = {}
for (const [part, entry] of Object.entries(font)) {
  if ('name' in entry) continue
  scales[part] = Object.fromEntries(
    Object.entries(entry).map(([key, step]) => [key, step.name]),
  )
}

const layout: LayoutConfig = {
  shorthands: Object.fromEntries(
    Object.entries(record(record(created).shorthands)).map(([key, value]) => [
      key,
      String(value),
    ]),
  ),
  tokenCategory: (prop) => {
    const code = codes[prop]
    return typeof code === 'number' ? names[code] || undefined : undefined
  },
  viewStyleProps: new Set(Object.keys(record(helpers.stylePropsView))),
  textStyleProps: new Set(Object.keys(record(helpers.stylePropsText))),
  unitless: new Set(Object.keys(record(helpers.stylePropsUnitless))),
  transformProps: new Set(Object.keys(record(helpers.stylePropsTransform))),
  tokens: Object.fromEntries(
    Object.entries(config.tokens).map(([group, entries]) => [
      group,
      Object.fromEntries(
        Object.entries(entries).map(([key, entry]) => [key, entry.name]),
      ),
    ]),
  ),
  themeKeys: new Set(Object.keys(config.themes.light ?? {})),
  font: {
    name: fontName,
    family:
      family && 'name' in family && typeof family.name === 'string'
        ? family.name
        : 'f-family',
    scales,
  },
  fonts: Object.fromEntries(
    Object.entries(config.fontsParsed)
      .filter(([name]) => name !== fontName)
      .map(([name, other]) => {
        const steps = (parts: typeof font) =>
          JSON.stringify(
            Object.entries(parts).map(([part, entry]) =>
              'name' in entry ? [] : [part, Object.values(entry).map((step) => step.val)],
            ),
          )
        const otherFamily = other.family
        return [
          name,
          steps(other) === steps(font) && otherFamily && 'name' in otherFamily
            ? `${String(otherFamily.name)}-${name}`
            : undefined,
        ]
      }),
  ),
  styleCompat:
    compat === 'legacy' || compat === 'react-native'
      ? (compat satisfies StyleCompat)
      : 'web',
  defaultPosition:
    typeof settings.defaultPosition === 'string' ? settings.defaultPosition : 'static',
  baseModule: base,
}

if (flags['base-file']) writeFileSync(flags['base-file'], layoutBaseModule(layout))

let total = 0
const reasons = new Map<string, number>()
for (const file of files) {
  const source = readFileSync(file, 'utf8')
  const { code, converted, skipped } = transformTamaguiLayout(source, file, layout)
  total += converted
  for (const [reason, count] of skipped)
    reasons.set(reason, (reasons.get(reason) ?? 0) + count)
  const held = [...skipped.values()].reduce((sum, count) => sum + count, 0)
  console.log(`${file}: ${converted} converted, ${held} stay on tamagui`)
  if (write && code !== source) writeFileSync(file, code)
}
const held = [...reasons.values()].reduce((sum, count) => sum + count, 0)
console.log(`\n${total} converted, ${held} stay on tamagui`)
for (const [reason, count] of [...reasons].sort((a, b) => b[1] - a[1]))
  console.log(`  ${count} ${reason}`)
