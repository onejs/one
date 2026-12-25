import { execFileSync } from 'node:child_process'
import { readFileSync } from 'node:fs'
import * as os from 'node:os'
import * as path from 'node:path'

// the team machine load governor SIGSTOPs a job and records the held pids in
// this ledger (`{ [rootPid]: [{ pid }] }`, `{}` when nothing is held). a plain
// setTimeout keeps running across that hold, and a stopped process also wakes
// with its whole budget already spent, so a browser launch the governor held
// fails for load it never caused. this deadline advances only while no held pid
// is this process, one of its ancestors, or one of its descendants, and never
// counts a gap longer than a few ticks (this process itself being stopped).
const LEDGER_PATH = path.join(
  process.env.TM_HOME || path.join(os.homedir(), '.team-machine'),
  'governor-pauses.json',
)
const TICK_MS = 500
const MAX_COUNTED_GAP_MS = TICK_MS * 3

function heldPids(): number[] {
  try {
    const ledger: Record<string, { pid: number }[]> = JSON.parse(
      readFileSync(LEDGER_PATH, 'utf8'),
    )
    return Object.values(ledger).flatMap((procs) => procs.map((proc) => proc.pid))
  } catch {
    return []
  }
}

// true when any held pid is this process, an ancestor, or a descendant.
function holdsThisProcessTree(held: number[]): boolean {
  const parents = new Map<number, number>()
  for (const line of execFileSync('ps', ['-A', '-o', 'pid=,ppid='], {
    encoding: 'utf8',
    windowsHide: true,
  }).split('\n')) {
    const [pid, ppid] = line.trim().split(/\s+/).map(Number)
    if (pid && ppid !== undefined) parents.set(pid, ppid)
  }
  const ancestors = new Set<number>()
  for (let pid: number | undefined = process.pid, hops = 0; pid && hops < 64; hops++) {
    ancestors.add(pid)
    pid = parents.get(pid)
  }
  // a held pid counts when it is this process or an ancestor, or when this
  // process is on its own parent chain. sharing a common ancestor does not.
  return held.some((start) => {
    if (ancestors.has(start)) return true
    for (let pid = parents.get(start), hops = 0; pid && hops < 64; hops++) {
      if (pid === process.pid) return true
      pid = parents.get(pid)
    }
    return false
  })
}

// calls `onExpire` once `budgetMs` of unheld time has passed. returns cancel.
export function startLaunchDeadline(budgetMs: number, onExpire: () => void): () => void {
  let remaining = budgetMs
  let last = Date.now()
  const poll = setInterval(() => {
    const now = Date.now()
    const elapsed = Math.min(now - last, MAX_COUNTED_GAP_MS)
    last = now
    const held = heldPids()
    if (held.length > 0 && holdsThisProcessTree(held)) return
    remaining -= elapsed
    if (remaining <= 0) {
      clearInterval(poll)
      onExpire()
    }
  }, TICK_MS)
  return () => clearInterval(poll)
}
