import { resolve } from 'node:path'
import { oneCommandUsage, parseOneOptions } from '../cli/cliArguments'
import type { OneUpdatesManifest } from './contract'

export function parseUpdatesPublish(args: string[]): {
  target: 'ios' | 'android'
  root: string
  out: string
  signingKey: string
  metadata: OneUpdatesManifest['metadata']
  contract: string | undefined
} {
  const { values } = parseOneOptions('updates', args)
  if (!values.out || !values['signing-key']) throw new Error(oneCommandUsage('updates'))
  const target = values.target ?? 'ios'
  if (target !== 'ios' && target !== 'android')
    throw new Error('--target must be ios or android')
  const metadata = Object.fromEntries(
    (values.metadata ?? []).map(
      (entry): [string, OneUpdatesManifest['metadata'][string]] => {
        const separator = entry.indexOf('=')
        if (separator < 1) throw new Error('--metadata requires key=value')
        const key = entry.slice(0, separator)
        const raw = entry.slice(separator + 1)
        try {
          const value: unknown = JSON.parse(raw)
          if (
            typeof value === 'string' ||
            typeof value === 'boolean' ||
            (typeof value === 'number' && Number.isFinite(value))
          )
            return [key, value]
        } catch {
          return [key, raw]
        }
        return [key, raw]
      },
    ),
  )
  return {
    target,
    root: resolve(values.root),
    out: values.out,
    signingKey: values['signing-key'],
    metadata,
    contract: values.contract || undefined,
  }
}
