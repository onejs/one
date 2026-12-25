export type BunEnvironment = Readonly<Record<string, string | undefined>>

// how the host runs a Bun compiler, how that compiler names a host path, and the environment
// it starts with, the given variables carried into it
export type BunCompiler = {
  readonly command: readonly [string, ...string[]]
  readonly path: (hostPath: string) => string
  readonly environment: (
    host: BunEnvironment,
    variables: Readonly<Record<string, string>>,
  ) => BunEnvironment
}

// a compiler the host runs itself, on the host's own paths and environment
export const hostBunCompiler = (
  command: readonly [string, ...string[]],
): BunCompiler => ({
  command,
  path: (hostPath) => hostPath,
  environment: (host, variables) => ({ ...host, ...variables }),
})
