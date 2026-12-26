import { existsSync, mkdirSync, readdirSync } from 'node:fs'
import { basename, dirname, join } from 'node:path'
import { linkFile } from '@one/bundler/host-files'

// absent in the installed CLI, which compiles app sources against the
// prebuilt runtime instead of staging the controls
const controls = join(import.meta.dirname, 'controls')
const hasControls = existsSync(controls)
export const androidControlFonts = [
  'res/font/material_symbols_outlined.ttf',
  'res/font/material_symbols_filled.ttf',
  'res/raw/material_symbols_license.txt',
]

export const androidControlSources = hasControls
  ? [
      ...readdirSync(controls)
        .filter((file) => file.endsWith('.kt'))
        .sort()
        .map((file) => join(controls, file)),
      ...androidControlFonts.map((file) => join(controls, file)),
      join(controls, 'ONE-LICENSE.txt'),
    ]
  : []

export function stageAndroidControlSources(library: string, kotlin: string) {
  mkdirSync(kotlin, { recursive: true })
  for (const file of androidControlSources) {
    if (file.endsWith('.kt')) {
      linkFile(file, join(kotlin, basename(file)), process.platform)
    } else if (basename(file) === 'ONE-LICENSE.txt') {
      const assets = join(library, 'src/main/assets')
      mkdirSync(assets, { recursive: true })
      linkFile(file, join(assets, 'one-android-controls-license.txt'), process.platform)
    } else {
      const resource = join(
        library,
        'src/main/res',
        basename(dirname(file)),
        basename(file),
      )
      mkdirSync(dirname(resource), { recursive: true })
      linkFile(file, resource, process.platform)
    }
  }
}
