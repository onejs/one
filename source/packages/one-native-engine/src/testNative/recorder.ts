import { rm } from 'node:fs/promises'

// runs a screen recorder until the returned function ends it
export async function recorder(
  args: string[],
  {
    started,
    stop,
  }: { started(log: string): boolean; stop(pid: number, log: string): unknown },
) {
  const process = Bun.spawn(args, {
    stdin: 'ignore',
    stdout: 'pipe',
    stderr: 'pipe',
    windowsHide: true,
  })
  let log = ''
  const ready = Promise.withResolvers<void>()
  const drained = Promise.all(
    [process.stdout, process.stderr].map(async (stream) => {
      const decoder = new TextDecoder()
      for await (const chunk of stream) {
        log += decoder.decode(chunk, { stream: true })
        if (started(log)) ready.resolve()
      }
    }),
  )
  const fail = async (problem: string) => {
    process.kill('SIGKILL')
    await drained
    throw new Error(`The screen recorder ${problem}: ${log.trim()}`)
  }
  const within = async <Value>(promise: Promise<Value>) => {
    const expired = Promise.withResolvers<'timeout'>()
    const timer = setTimeout(() => expired.resolve('timeout'), 15_000)
    try {
      return await Promise.race([promise, expired.promise])
    } finally {
      clearTimeout(timer)
    }
  }
  const start = await within(
    Promise.race([ready.promise, process.exited.then(() => 'exited' as const)]),
  )
  if (start) await fail(start === 'timeout' ? 'did not start' : 'failed')
  return async () => {
    if (process.exitCode !== null) await fail('stopped early')
    await stop(process.pid, log)
    if ((await within(process.exited)) === 'timeout') await fail('did not stop')
    await drained
    if (process.exitCode) await fail('failed')
  }
}

export async function recordSimulator(device: string, file: string) {
  const remove = async (error: unknown) => {
    await rm(file, { force: true })
    throw error
  }
  const stop = await recorder(
    ['xcrun', 'simctl', 'io', device, 'recordVideo', '--codec=h264', '--force', file],
    {
      started: (log) => log.includes('Recording started'),
      stop: (pid) => process.kill(pid, 'SIGINT'),
    },
  ).catch(remove)
  return () => stop().catch(remove)
}
