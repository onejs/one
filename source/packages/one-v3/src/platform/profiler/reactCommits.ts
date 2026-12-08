import { Default, Urgent } from '../../react-runtime/lanes'
import type {
  ComponentRender,
  ComponentReparent,
} from '../../react-runtime/renderDiagnostics'

type ProfilerComponentReparent = {
  count: number
  maxSubtree: number
  keyChanged: boolean
  previousParent: string
  nextParent: string
}

export type ProfilerComponentEntry = {
  name: string
  count: number
  durationMs: number
  reparented?: ProfilerComponentReparent
}

export type ProfilerCommitTiming = {
  commit: number
  startMs: number
  durationMs: number
  flushMs: number
}

export type ProfilerCommitEntry = ProfilerCommitTiming & {
  interactionAtCommit?: boolean
  components: ProfilerComponentEntry[]
}

type ComponentTiming = ProfilerComponentEntry & {
  maxMs: number
  samples?: Array<
    Omit<ComponentRender, 'name' | 'lane'> & { lane: 'Urgent' | 'Default' | 'Transition' }
  >
}

function mergeReparent(
  current: ProfilerComponentReparent | undefined,
  reparent: ComponentReparent,
): ProfilerComponentReparent {
  if (!current) {
    return {
      count: 1,
      maxSubtree: reparent.subtree,
      keyChanged: reparent.keyChanged,
      previousParent: reparent.previousParent,
      nextParent: reparent.nextParent,
    }
  }
  const replaceMeta = reparent.subtree > current.maxSubtree
  return {
    count: current.count + 1,
    maxSubtree: Math.max(current.maxSubtree, reparent.subtree),
    keyChanged: current.keyChanged || reparent.keyChanged,
    previousParent: replaceMeta ? reparent.previousParent : current.previousParent,
    nextParent: replaceMeta ? reparent.nextParent : current.nextParent,
  }
}

export function summarizeComponentRenders(
  renders: readonly ComponentRender[],
  detailed: boolean,
) {
  const components = new Map<string, ComponentTiming>()
  for (const render of renders) {
    let component = components.get(render.name)
    if (!component) {
      component = { name: render.name, count: 0, durationMs: 0, maxMs: 0 }
      components.set(render.name, component)
    }
    component.count++
    component.durationMs += render.ms
    component.maxMs = Math.max(component.maxMs, render.ms)
    if (render.reparent) {
      component.reparented = mergeReparent(component.reparented, render.reparent)
    }
    if (detailed) {
      ;(component.samples ??= []).push({
        lane:
          render.lane === Urgent
            ? 'Urgent'
            : render.lane === Default
              ? 'Default'
              : 'Transition',
        hook: render.hook,
        trigger: render.trigger,
        interaction: render.interaction,
        ms: render.ms,
        ...(render.reparent ? { reparent: render.reparent } : {}),
      })
    }
  }
  return [...components.values()]
}
