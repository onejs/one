// inlined into the detached playwright host, so keep this function self-contained.
export function browserProfileProcesses(
  profileDir: string,
  {
    execSync,
    readdirSync,
    readFileSync,
  }: {
    execSync: (
      command: string,
      options: { stdio: ['ignore', 'pipe', 'ignore']; maxBuffer: number },
    ) => Buffer
    readdirSync: typeof import('node:fs').readdirSync
    readFileSync: typeof import('node:fs').readFileSync
  },
  platform = process.platform,
) {
  const matches: [number, string][] = []
  const flag = '--user-data-dir=' + profileDir
  try {
    // minimal linux images have no ps. compare complete arguments so a longer
    // profile name never makes a different browser look like ours.
    if (platform === 'linux') {
      for (const name of readdirSync('/proc')) {
        if (!/^\d+$/.test(name) || Number(name) === process.pid) continue
        let args: string[]
        try {
          args = readFileSync('/proc/' + name + '/cmdline', 'utf8').split('\0')
        } catch {
          continue // a process can exit during the scan
        }
        if (args.includes(flag)) matches.push([Number(name), args.join(' ').trim()])
      }
    } else if (platform !== 'win32') {
      const rows = execSync('ps -axo pid=,command=', {
        stdio: ['ignore', 'pipe', 'ignore'],
        maxBuffer: Infinity,
      })
      for (const line of rows.toString().split('\n')) {
        const match = /^(\d+)\s+(.*)$/.exec(line.trim())
        if (!match || Number(match[1]) === process.pid) continue
        const command = match[2]!
        if ((' ' + command + ' ').includes(' ' + flag + ' '))
          matches.push([Number(match[1]), command])
      }
    }
    return matches
  } catch (error) {
    throw new Error(
      '[playwright-driver] cannot establish browser profile ownership: ' + String(error),
    )
  }
}
