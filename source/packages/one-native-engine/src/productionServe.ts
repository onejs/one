import { once } from 'node:events'
import { existsSync } from 'node:fs'
import { createServer } from 'node:http'
import { join, relative } from 'node:path'
import { pathToFileURL } from 'node:url'
import type { RequestListener } from 'node:http'

export async function serveProduction(outdir: string, port: number, host: string) {
  process.env.NODE_ENV = 'production'
  const file = join(outdir, 'server/serve.mjs')
  if (!existsSync(file)) {
    const directory = relative(process.cwd(), outdir) || '.'
    throw new Error(
      existsSync(join(outdir, 'server/server.mjs'))
        ? `The build in ${directory} is a Cloudflare Worker. Run it with wrangler dev.`
        : `No production build in ${directory}. Run one build first.`,
    )
  }
  const { default: handle }: { default: RequestListener } = await import(
    pathToFileURL(file).href
  )
  const server = createServer(handle).listen(port, host)
  await once(server, 'listening')
  const address = server.address()
  if (!address || typeof address === 'string')
    throw new Error('One server did not bind a TCP port')
  const url = new URL(`http://${host.includes(':') ? `[${host}]` : host}:${address.port}`)
  return {
    url,
    close: () =>
      new Promise<void>((resolve, reject) =>
        server.close((error) => (error ? reject(error) : resolve())),
      ),
  }
}
