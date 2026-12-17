import { createServer as createNetServer } from 'node:net'

// shared ephemeral-port reservation for proof scripts (single owner;
// peach-cloud-nano-metering-proof and peach-cloud-pennywise-mutation-proof
// previously carried identical copies).

export async function reservePort(): Promise<number> {
  const server = createNetServer()
  await new Promise<void>((resolveListen, reject) => {
    server.once('error', reject)
    server.listen(0, '127.0.0.1', resolveListen)
  })
  const address = server.address()
  if (!address || typeof address === 'string') {
    throw new Error('failed to reserve a local port')
  }
  await new Promise<void>((resolveClose, reject) =>
    server.close((error) => (error ? reject(error) : resolveClose())),
  )
  return address.port
}
