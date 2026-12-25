type CommandLineHost = {
  readonly platform: NodeJS.Platform
  readonly environment: Readonly<Record<string, string | undefined>>
}

// Windows writes each argument quoted, escaping its quotes and backslashes; POSIX passes
// each as its bytes, a NUL and a pointer
function argumentCost(argument: string, platform: NodeJS.Platform) {
  return platform === 'win32'
    ? argument.length + 3 + (argument.match(/["\\]/g)?.length ?? 0)
    : Buffer.byteLength(argument) + 9
}

// CreateProcess takes a 32,767-character command line
// (https://learn.microsoft.com/windows/win32/api/processthreadsapi/nf-processthreadsapi-createprocessw);
// POSIX hosts share ARG_MAX, 1 MiB on macOS and more on Linux, with the environment, and a
// caller leaves 2,048 bytes of it free, as xargs does
// (https://pubs.opengroup.org/onlinepubs/9799919799/utilities/xargs.html)
export function commandLineBudget({ platform, environment }: CommandLineHost) {
  if (platform === 'win32') return 32_767
  let environmentSize = 0
  for (const [name, value] of Object.entries(environment))
    if (value !== undefined)
      environmentSize += Buffer.byteLength(name) + Buffer.byteLength(value) + 10
  return 1024 * 1024 - 2048 - environmentSize
}

// the fewest runs of `command` that together pass every item and each fit the host's command line
export function commandLineBatches(
  command: readonly string[],
  items: readonly string[],
  host: CommandLineHost,
): readonly (readonly string[])[] {
  const budget = commandLineBudget(host)
  const fixed = command.reduce(
    (size, argument) => size + argumentCost(argument, host.platform),
    0,
  )
  const batches: string[][] = []
  let batch: string[] = []
  let size = fixed
  for (const item of items) {
    const cost = argumentCost(item, host.platform)
    if (fixed + cost > budget)
      throw new Error(
        `This argument does not fit a ${host.platform} command line: ${item}`,
      )
    if (size + cost > budget) {
      batches.push(batch)
      batch = []
      size = fixed
    }
    batch.push(item)
    size += cost
  }
  if (batch.length) batches.push(batch)
  return batches
}
