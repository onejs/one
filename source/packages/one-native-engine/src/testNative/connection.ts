import { randomUUID } from 'node:crypto'
import { record } from './transport'
import type { ServerWebSocket } from 'bun'

type Reply = (value: unknown) => void

export function nativeTestConnection(platform: 'iOS' | 'Windows') {
  const path = '/' + randomUUID()
  const connected = Promise.withResolvers<void>()
  const pending = new Map<number, { resolve: Reply; reject: (error: Error) => void }>()
  const expired = new Set<number>()
  let socket: ServerWebSocket<undefined> | undefined
  let failure: Error | undefined
  let nextId = 0

  function disconnect(error: Error) {
    if (failure) return
    failure = error
    connected.resolve()
    for (const { reject } of pending.values()) reject(error)
    pending.clear()
  }

  const server = Bun.serve<undefined>({
    hostname: '127.0.0.1',
    port: 0,
    fetch(request, server) {
      if (new URL(request.url).pathname === path && !socket && !failure) {
        if (server.upgrade(request, { data: undefined })) return
      }
      return new Response(null, { status: 404 })
    },
    websocket: {
      open(connection) {
        if (socket) {
          connection.close()
          return
        }
        socket = connection
        connected.resolve()
      },
      message(connection, message) {
        if (connection !== socket) return
        try {
          const reply: unknown = typeof message === 'string' ? JSON.parse(message) : null
          if (!record(reply) || typeof reply.id !== 'number')
            throw new Error(`Invalid ${platform} test response`)
          const request = pending.get(reply.id)
          if (expired.delete(reply.id)) return
          if (!request) throw new Error(`Unexpected ${platform} test response`)
          pending.delete(reply.id)
          if (typeof reply.error === 'string') request.reject(new Error(reply.error))
          else if (Object.hasOwn(reply, 'result')) request.resolve(reply.result)
          else request.reject(new Error(`Invalid ${platform} test result`))
        } catch (error) {
          disconnect(error instanceof Error ? error : new Error(String(error)))
          connection.close()
        }
      },
      close(connection) {
        if (socket === connection)
          disconnect(new Error(`The ${platform} test app disconnected`))
      },
    },
  })

  async function beforeDeadline<T>(
    operation: string,
    work: Promise<T>,
    fence?: number,
    timeoutMs = 5000,
  ) {
    let timeout: ReturnType<typeof setTimeout> | undefined
    try {
      return await Promise.race([
        work,
        new Promise<never>((_, reject) => {
          timeout = setTimeout(() => {
            const error = new Error(
              `The ${platform} test app did not acknowledge ${operation}`,
            )
            if (fence === undefined) {
              disconnect(error)
              socket?.close()
            } else {
              pending.delete(fence)
              expired.add(fence)
            }
            reject(error)
          }, timeoutMs)
        }),
      ])
    } finally {
      clearTimeout(timeout)
    }
  }

  return {
    url: `ws://127.0.0.1:${server.port}${path}`,
    async ready() {
      await beforeDeadline('launch', connected.promise)
      if (failure) throw failure
    },
    async request(
      method: string,
      params?: Record<string, unknown>,
      timeoutMs?: number,
    ): Promise<unknown> {
      if (failure) throw failure
      if (!socket) throw new Error(`The ${platform} test app is not connected`)
      const id = ++nextId
      const reply = Promise.withResolvers<unknown>()
      pending.set(id, reply)
      if (!socket.send(JSON.stringify({ id, method, params }))) {
        disconnect(new Error(`Could not send a test request to ${platform}`))
        socket.close()
      }
      return beforeDeadline(
        method,
        reply.promise,
        method === 'settle' ? id : undefined,
        timeoutMs,
      )
    },
    async close() {
      disconnect(new Error(`The ${platform} test session closed`))
      await server.stop(true)
    },
  }
}
