import {
  PointerPhase,
  type PeachCore,
  type PeachEvent,
  type PeachSurface,
} from '@one/runtime/web/coreContract'
import { z } from 'zod'

const eventSchema = z.object({
  frame: z.number().int().nonnegative().optional(),
  pointer: z.number().int().nonnegative().max(0xffff_ffff),
  phase: z.enum(['down', 'move', 'up', 'cancel', 'stationary']),
  ms: z.number().finite().nonnegative(),
  x: z.number().finite(),
  y: z.number().finite(),
})

const traceSchema = z
  .object({
    schema: z.literal('native-pointer-trace-v1'),
    platform: z.enum(['ios', 'android']),
    case: z.string().min(1),
    coordinateSpace: z.enum(['window-points', 'screen-pixels']),
    width: z.number().finite().positive(),
    height: z.number().finite().positive(),
    scale: z.number().finite().positive(),
    osVersion: z.string(),
    clock: z.literal('system-uptime'),
    startUptimeMs: z.number().finite().nonnegative(),
    events: z.array(eventSchema).min(1),
    actions: z.array(z.record(z.string(), z.unknown())),
  })
  .passthrough()
  .superRefine((trace, context) => {
    let time = 0
    let frame = -1
    let multiTouch = false
    const framePointers = new Set<number>()
    const active = new Set<number>()
    trace.events.forEach((event, index) => {
      let error: string | undefined
      if (event.ms < time) error = 'pointer samples must be in recorded time order'
      else if (event.phase === 'down') {
        if (active.has(event.pointer)) error = 'pointer is already down'
        active.add(event.pointer)
        multiTouch ||= active.size > 1
      } else {
        if (!active.has(event.pointer)) error = 'pointer sample has no preceding down'
        if (event.phase === 'up' || event.phase === 'cancel') active.delete(event.pointer)
      }
      if (event.frame !== undefined) {
        if (event.frame < frame) error = 'native frames must be in recorded order'
        if (event.frame !== frame) framePointers.clear()
        if (framePointers.has(event.pointer))
          error = 'pointer appears twice in a native frame'
        framePointers.add(event.pointer)
        frame = event.frame
      }
      if (error)
        context.addIssue({ code: 'custom', message: error, path: ['events', index] })
      time = event.ms
    })
    if (active.size)
      context.addIssue({ code: 'custom', message: 'trace ends with pointers down' })
    if (
      (multiTouch || trace.events.some((event) => event.frame !== undefined)) &&
      trace.events.some((event) => event.frame === undefined)
    )
      context.addIssue({
        code: 'custom',
        message: 'multi-touch replay requires native frame IDs',
      })
  })

export type NativePointerTrace = z.infer<typeof traceSchema>

export function parseNativePointerTrace(input: unknown): NativePointerTrace {
  return traceSchema.parse(input)
}

export function nativeTraceViewport(trace: NativePointerTrace) {
  const divisor = trace.coordinateSpace === 'screen-pixels' ? trace.scale : 1
  return {
    width: trace.width / divisor,
    height: trace.height / divisor,
    scale: trace.scale,
  }
}

// the caller mounts the recorded fixture; observations never become replay input.
export function replayNativePointerTrace(
  core: PeachCore,
  surface: PeachSurface,
  trace: NativePointerTrace,
): PeachEvent[] {
  const divisor = trace.coordinateSpace === 'screen-pixels' ? trace.scale : 1
  const events: PeachEvent[] = []
  const active = new Set<number>()
  const phases = ['down', 'move', 'up', 'cancel'] satisfies (keyof typeof PointerPhase)[]
  for (let at = 0; at < trace.events.length; ) {
    const first = trace.events[at]!
    let end = at + 1
    if (first.frame !== undefined)
      while (end < trace.events.length && trace.events[end]!.frame === first.frame) end++
    const samples = trace.events.slice(at, end)
    const time = samples[samples.length - 1]!.ms
    core.frame(surface, time)
    const changed = phases.filter((phase) =>
      samples.some((sample) => sample.phase === phase),
    )
    if (!changed.length) changed.push('move')
    for (const phase of changed) {
      core.pointers(
        surface,
        PointerPhase[phase],
        samples
          .filter((sample) => sample.phase === phase || active.has(sample.pointer))
          .map((sample) => ({
            pointer: sample.pointer,
            x: sample.x / divisor,
            y: sample.y / divisor,
            stationary: sample.phase !== phase,
          })),
        time,
      )
      for (const sample of samples) {
        if (sample.phase !== phase) continue
        if (phase === 'down') active.add(sample.pointer)
        else if (phase === 'up' || phase === 'cancel') active.delete(sample.pointer)
      }
    }
    events.push(...core.drainEvents())
    at = end
  }
  return events
}
