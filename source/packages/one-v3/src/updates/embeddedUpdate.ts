import { createHash, randomUUID } from 'node:crypto'
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs'
import { dirname } from 'node:path'
import type { OneNativeApp } from '@one/bundler/project-options'

// the update identity a release binary embeds: its server, key and the id and
// date of the app it carries, which stay the same while the program is unchanged
export function embeddedUpdate({
  app,
  platform,
  identity,
  program,
  receipt,
  loopback,
}: {
  app: OneNativeApp | undefined
  platform: 'iOS' | 'Android'
  identity: unknown[]
  program: string
  receipt: string
  // a simulator or emulator build may use a plain http server on this machine
  loopback: readonly string[]
}) {
  const publicKey = process.env.ONE_UPDATES_PUBLIC_KEY
  const updates = app?.updates
  if (!updates?.url || !publicKey) return undefined
  const address = new URL(updates.url)
  if (
    (address.protocol !== 'https:' &&
      !(address.protocol === 'http:' && loopback.includes(address.hostname))) ||
    address.username ||
    address.password ||
    address.search ||
    address.hash
  )
    throw new Error(`the ${platform} update server requires an HTTPS base URL`)
  if (
    !/^[A-Za-z0-9._-]+$/.test(updates.runtimeVersion) ||
    /^\.{1,2}$/.test(updates.runtimeVersion)
  )
    throw new Error(`the ${platform} update runtime version must be a URL path segment`)
  const rawKey = Buffer.from(publicKey, 'base64')
  if (rawKey.length !== 32 || rawKey.toString('base64') !== publicKey)
    throw new Error('ONE_UPDATES_PUBLIC_KEY must be a base64 Ed25519 public key')
  const key = createHash('sha256')
    .update(
      JSON.stringify([...identity, updates.runtimeVersion, address.href, publicKey]),
    )
    .update(readFileSync(program))
    .digest('hex')
  const previous: { key: string; id: string; createdAt: string } | undefined = existsSync(
    receipt,
  )
    ? JSON.parse(readFileSync(receipt, 'utf8'))
    : undefined
  const embedded =
    previous?.key === key
      ? previous
      : { key, id: randomUUID(), createdAt: new Date().toISOString() }
  mkdirSync(dirname(receipt), { recursive: true })
  writeFileSync(receipt, JSON.stringify(embedded))
  return {
    url: address.href,
    runtimeVersion: updates.runtimeVersion,
    publicKey,
    embeddedId: embedded.id,
    embeddedCreatedAt: embedded.createdAt,
  }
}
