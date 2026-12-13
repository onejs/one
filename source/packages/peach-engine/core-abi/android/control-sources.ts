import { existsSync, mkdirSync, readdirSync, symlinkSync } from 'node:fs'
import { basename, dirname, join } from 'node:path'

// absent in the installed CLI, which compiles app sources against the
// prebuilt runtime instead of staging the controls
const controls = join(import.meta.dirname, 'controls')
const hasControls = existsSync(controls)
const fonts = [
  'font/material_symbols_outlined.ttf',
  'font/material_symbols_filled.ttf',
  'raw/material_symbols_license.txt',
]

export const androidControlSources = hasControls
  ? [
      ...readdirSync(controls)
        .filter((file) => file.endsWith('.kt'))
        .sort()
        .map((file) => join(controls, file)),
      ...fonts.map((file) => join(controls, 'res', file)),
      join(controls, 'ONE-LICENSE.txt'),
    ]
  : []

export function stageAndroidControlSources(library: string, kotlin: string) {
  mkdirSync(kotlin, { recursive: true })
  for (const file of androidControlSources) {
    if (file.endsWith('.kt')) {
      symlinkSync(file, join(kotlin, basename(file)))
    } else if (basename(file) === 'ONE-LICENSE.txt') {
      const assets = join(library, 'src/main/assets')
      mkdirSync(assets, { recursive: true })
      symlinkSync(file, join(assets, 'one-android-controls-license.txt'))
    } else {
      const resource = join(
        library,
        'src/main/res',
        basename(dirname(file)),
        basename(file),
      )
      mkdirSync(dirname(resource), { recursive: true })
      symlinkSync(file, resource)
    }
  }
}
