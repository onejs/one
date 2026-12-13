import { readdirSync, readFileSync } from 'node:fs'
import { join } from 'node:path'
import {
  PEACH_GUEST_SERVICE_MODULE,
  PEACH_GUEST_SERVICE_PREFIX,
  peachGuestServiceAllowlist,
  peachGuestServiceNames,
} from '../../../peach-kit/src/guest-engine-services'
import { isGuestEngineSource } from './engineSources'

export function guestHostImportPolicy(native: string) {
  const allowed = new Set<string>(peachGuestServiceNames)
  if (allowed.size !== peachGuestServiceNames.length) {
    throw new Error('duplicate guest host import')
  }
  const definitions = peachGuestServiceNames.map(
    (name) =>
      `#define PEACH_GUEST_HOST_${name}(ret, params) extern "C" ret ${name} params __asm__("${PEACH_GUEST_SERVICE_PREFIX}${name}") __attribute__((import_module("${PEACH_GUEST_SERVICE_MODULE}")));`,
  )
  const declarations = new Set<string>()
  for (const file of readdirSync(native, { recursive: true, encoding: 'utf8' })) {
    if (!isGuestEngineSource(file, native) || !/\.(cpp|cc|h|hpp|inc|mm)$/.test(file))
      continue
    for (const [, name] of readFileSync(join(native, file), 'utf8').matchAll(
      /^\s*PEACH_HOST_IMPORT\s*\(\s*[^,]+,\s*(\w+)\s*,/gm,
    )) {
      if (name) declarations.add(name)
    }
  }
  const missing = [...declarations].filter((name) => !allowed.has(name)).sort()
  const stale = [...allowed].filter((name) => !declarations.has(name)).sort()
  if (missing.length || stale.length)
    throw new Error(
      [
        missing.length ? `unclassified guest host imports: ${missing.join(', ')}` : '',
        stale.length ? `stale guest host imports: ${stale.join(', ')}` : '',
      ]
        .filter(Boolean)
        .join('\n'),
    )
  return {
    header: definitions.join('\n') + '\n',
    serviceSymbols: peachGuestServiceAllowlist,
  }
}
