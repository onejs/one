import { mkdirSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { parseArgs } from 'node:util'
import { bundleDesktopApp } from '../desktop/bundle'
import { nativeBundleOptions } from '../native/bundle-options'

if (import.meta.main) {
  const { values } = parseArgs({
    options: {
      project: { type: 'string' },
      config: { type: 'string' },
      routes: { type: 'string' },
      out: { type: 'string' },
    },
  })
  if (!values.project || !values.routes || !values.out)
    throw new Error(
      'usage: bundle.ts --project <directory> --routes <directory> --out <directory>',
    )
  const config = await nativeBundleOptions(values.config, resolve(values.project))
  const output = resolve(values.out)
  mkdirSync(output, { recursive: true })
  const { code } = await bundleDesktopApp({
    platform: 'windows',
    root: config.projectRoot,
    output,
    routes: values.routes,
    plugins: config.plugins,
  })
  writeFileSync(join(output, 'app.js'), code)
}
