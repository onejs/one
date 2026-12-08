import { PeachInstance } from '../web/react-client'
import { dispatchNativeCommand } from './commands'
import { findNodeHandle, instanceForTag } from './tags'
import type {} from './hostCallContract'

const nodes = new WeakMap<PeachInstance, CoreUINode>()

export class CoreUINode {
  constructor(readonly instance: PeachInstance) {}

  get id() {
    return findNodeHandle(this.instance)!
  }

  get parent(): CoreUINode | null {
    const parent = this.instance.parent
    return parent instanceof PeachInstance ? uiNode(parent) : null
  }

  focus() {
    dispatchNativeCommand(this.instance.node, 'focus', [])
  }

  blur() {
    dispatchNativeCommand(this.instance.node, 'blur', [])
  }
}

function uiNode(instance: PeachInstance): CoreUINode {
  let node = nodes.get(instance)
  if (!node) {
    node = new CoreUINode(instance)
    nodes.set(instance, node)
  }
  return node
}

export function getCoreUINode(target: unknown): CoreUINode | null {
  if (target instanceof CoreUINode) return target
  const tag = findNodeHandle(target)
  if (tag === null) return null
  const instance = instanceForTag(tag)
  return instance ? uiNode(instance) : null
}

export function measureCoreNode(target: unknown) {
  const node = getCoreUINode(target)
  return node ? __peachCall('uiMeasure', node.instance.node) : null
}

export function measureCoreNodeRelativeTo(target: unknown, relative: unknown) {
  const node = getCoreUINode(target)
  const ancestor = getCoreUINode(relative)
  if (!node || !ancestor) return null
  let current = node
  while (current !== ancestor) {
    const parent = current.parent
    if (!parent) return null
    current = parent
  }
  return __peachCall('uiMeasureLayout', node.instance.node, ancestor.instance.node)
}

export function findCoreNodeAtPoint(
  node: CoreUINode,
  x: number,
  y: number,
): CoreUINode | null {
  const frame = measureCoreNode(node)
  return frame ? findCoreNodeAtWindowPoint(node, x + frame.pageX, y + frame.pageY) : null
}

function findCoreNodeAtWindowPoint(
  node: CoreUINode,
  x: number,
  y: number,
): CoreUINode | null {
  const frame = measureCoreNode(node)
  if (
    !frame ||
    x < frame.pageX ||
    y < frame.pageY ||
    x > frame.pageX + frame.width ||
    y > frame.pageY + frame.height
  )
    return null
  for (let i = node.instance.children.length - 1; i >= 0; i--) {
    const child = node.instance.children[i]
    if (child) {
      const hit = findCoreNodeAtWindowPoint(uiNode(child), x, y)
      if (hit) return hit
    }
  }
  return node
}
