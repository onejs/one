import { createConnection } from 'node:net'

// a factory wave occupies one dev-stack slot: a PORT_OFFSET, its own
// `.limesync-<offset>` database, its own vite dep caches, and its own browser. what
// two waves must never share is a slot, not a machine. the wave lock was a
// single host-wide port, so a second driver failed with EADDRINUSE however it
// was slotted, and the host ran one wave at a time no matter how much headroom
// it had. one lock port per slot keeps the invariant that matters and lets a
// host run as many waves as it has slots.
//
// the bound port is the lock: a holder binds it before prepare touches a slot,
// transfers its owner to the driver, and exits when that owner dies. the
// descriptor beside it only names its owner. stack mutation checks the bound
// port during preparation and shares the wave resource once the driver runs.

// slot 0 is the unslotted wave, which keeps the historical lock port. the rest
// are the prepared stack slots wave-slot.ts rotates over.
export const FACTORY_WAVE_SLOT_OFFSETS: readonly number[] = [
  0, 830, 840, 850, 860, 870, 880,
]

// the two slots a launch rotates over unless it names one
export const FACTORY_WAVE_ROTATION_OFFSETS: readonly number[] = [850, 860]

const FACTORY_WAVE_LOCK_PORT_BASE = 47_831

export const FACTORY_WAVE_INFO_DIR = '/tmp/build-orchestrator-e2e'

export function factoryWaveSlotIndex(portOffset: number): number {
  const index = FACTORY_WAVE_SLOT_OFFSETS.indexOf(portOffset)
  if (index === -1) {
    throw new Error(
      `PORT_OFFSET=${portOffset} is not a factory wave slot, so it has no wave lock port; prepare one of ${FACTORY_WAVE_SLOT_OFFSETS.join(', ')} with scripts/debug/wave-slot.ts`,
    )
  }
  return index
}

// contiguous from the base so heavy.sh can probe the whole band as a range
// without carrying a second copy of the offset list.
export function factoryWaveLockPort(portOffset: number): number {
  const index = factoryWaveSlotIndex(portOffset)
  const ports = process.env.CONTRAST_HEAVY_WAVE_PORTS?.trim().split(/\s+/)
  const port = ports ? Number(ports[index]) : FACTORY_WAVE_LOCK_PORT_BASE + index
  if (!Number.isSafeInteger(port) || port <= 0 || port > 65535)
    throw new Error('invalid wave lock port')
  return port
}

// named by lock port rather than offset so a reader that probed a live port can
// find the owner without knowing which offset maps to it.
export function factoryWaveInfoPath(portOffset: number): string {
  const directory = process.env.CONTRAST_HEAVY_WAVE_INFO_DIR ?? FACTORY_WAVE_INFO_DIR
  return `${directory}/active-wave-info-${factoryWaveLockPort(portOffset)}`
}

// the heavy claim a wave holds. waves used to take --exclusive, which stops
// every other job on the box for the whole run and therefore parked a second
// wave behind the first for its entire life. two waves on different slots
// corrupt nothing of each other's, so they exclude per slot instead: the same
// slot still serializes, and the wave/validation interlock still keeps repo
// validation out of every wave.
export function factoryWaveSlotResourceKey(portOffset: number): string {
  return `factory-wave-slot-${portOffset}`
}

// preparation predates the native grant. refuse mutation while its kernel
// listener owns the slot; a connection refusal proves that no listener holds it.
export async function factoryWavePreparationHeld(port: number): Promise<boolean> {
  if (!Number.isSafeInteger(port) || port < 0 || port > 65535)
    throw new Error('invalid preparation port')
  if (!port) return false
  return new Promise<boolean>((resolve, reject) => {
    const socket = createConnection({ host: '127.0.0.1', port })
    socket.once('connect', () => {
      socket.destroy()
      resolve(true)
    })
    socket.once('error', (error: NodeJS.ErrnoException) => {
      socket.destroy()
      if (error.code === 'ECONNREFUSED') resolve(false)
      else reject(error)
    })
  })
}

// heavy only needs this mapping for commands that mutate a dev stack.
if (import.meta.main) {
  const offset = Number(process.argv[2])
  if (!Number.isSafeInteger(offset) || offset < 0) throw new Error('invalid PORT_OFFSET')
  const index = FACTORY_WAVE_SLOT_OFFSETS.indexOf(offset)
  const lockPort = index < 0 ? 0 : factoryWaveLockPort(offset)
  console.log(`${factoryWaveSlotResourceKey(offset)} ${lockPort}`)
}
