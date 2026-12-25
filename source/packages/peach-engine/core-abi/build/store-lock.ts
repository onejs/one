import { linkSync, readFileSync } from 'node:fs'

const errorCode = (error: unknown) =>
  error instanceof Error && 'code' in error ? error.code : undefined

// the pid a store lock names, or '' while no build holds it
export function storeLockOwner(lock: string): string {
  try {
    return readFileSync(lock, 'utf8')
  } catch (error) {
    if (errorCode(error) === 'ENOENT') return ''
    throw error
  }
}

// linking a claim that already names its owner takes the lock and identifies it in one step
export function takeStoreLock(claim: string, lock: string): boolean {
  try {
    linkSync(claim, lock)
    return true
  } catch (error) {
    if (errorCode(error) === 'EEXIST') return false
    throw error
  }
}

// signal 0 tests a pid without signalling it; EPERM names a live process another user owns
export function storeLockOwnerLives(owner: string): boolean {
  const pid = Number(owner)
  if (!Number.isSafeInteger(pid) || pid <= 0) return false
  try {
    process.kill(pid, 0)
    return true
  } catch (error) {
    if (errorCode(error) === 'ESRCH') return false
    if (errorCode(error) === 'EPERM') return true
    throw error
  }
}
