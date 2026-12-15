// the installed one binary is bun compiled with one's cli as its entry: a child
// started from it runs bun's own cli only when BUN_BE_BUN is set, which plain bun
// ignores. every child that should be bun takes both from here.
export const bunExecutable = process.execPath

export function bunEnvironment(env: NodeJS.ProcessEnv = process.env): NodeJS.ProcessEnv {
  return { ...env, BUN_BE_BUN: '1' }
}

// the linker needs the same embedded framework filesystem as the dev server.
if (process.send && process.argv[2] === 'one:dev-ssr') {
  const { linkDevSsr } = await import('./devSsrLink')
  await linkDevSsr()
  process.exit(0)
}
