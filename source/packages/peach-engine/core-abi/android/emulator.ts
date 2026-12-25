type Start = (
  command: string[],
  options: { stdio: ['ignore', 'ignore', 'ignore']; windowsHide: boolean },
) => { readonly exited: Promise<number>; unref(): void }

// the emulator starts for its own window, which windowsHide would start hidden on Windows: a
// program started with SW_HIDE shows its first window that way
export function startEmulator(emulator: string, avd: string, start: Start = Bun.spawn) {
  const started = start([emulator, '-avd', avd], {
    stdio: ['ignore', 'ignore', 'ignore'],
    windowsHide: false,
  })
  started.unref()
  return started
}
