import { mkdirSync, writeFileSync } from 'node:fs'
import { relative, resolve } from 'node:path'
import { pathToFileURL } from 'node:url'
import { parseArgs } from 'node:util'
import { exportTamaguiTheme, readTamaguiConfig } from './tamaguiTheme'

const { positionals, values } = parseArgs({
  allowPositionals: true,
  options: { scope: { type: 'string', multiple: true } },
})
const [configPath, outDirectory] = positionals
if (positionals.length !== 2 || !configPath || !outDirectory) {
  throw new Error(
    'usage: tamaguiThemeCli.ts <tamagui config module> <out directory> [--scope <name> ...]',
  )
}
const module: Record<string, unknown> = await import(
  pathToFileURL(resolve(configPath)).href
)
const config = readTamaguiConfig(module.config ?? module.default)
const out = resolve(outDirectory)
const { css, palettes } = exportTamaguiTheme(config, configPath, values.scope)
mkdirSync(out, { recursive: true })
writeFileSync(resolve(out, 'theme.css'), css)
writeFileSync(resolve(out, 'themes.ts'), palettes)
console.log(
  `wrote ${relative(process.cwd(), out)}/theme.css (${css.length} bytes) and themes.ts (${palettes.length} bytes)`,
)
