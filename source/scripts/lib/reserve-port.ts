import { randomInt } from 'node:crypto'
import { createServer } from 'node:net'

async function bindable(port: number, host: string) {
  const server = createServer()
  return new Promise<boolean>((resolve) => {
    server.once('error', () => resolve(false))
    server.listen(port, host, () => server.close(() => resolve(true)))
  })
}

// a free port the kernel gives to nobody else: linux hands 32768 and up to outgoing
// connections, macOS 49152 and up, so one of those can be taken before its caller binds it.
// the dev-server scanner reads everything under 20000.
export async function reservePort(): Promise<number> {
  for (let attempt = 0; attempt < 100; attempt++) {
    const port = randomInt(20_000, 32_768)
    // macOS binds loopback beside a wildcard listener, so both have to be free
    if ((await bindable(port, '127.0.0.1')) && (await bindable(port, '0.0.0.0')))
      return port
  }
  throw new Error('no free local port between 20000 and 32767')
}
