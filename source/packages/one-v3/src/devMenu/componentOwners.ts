import { fiberDisplayName, stockFiberRoots } from '@one/runtime/web/react-client'

// component names around host nodes, nearest first, for dev tools that point at
// what is on screen. walks the committed trees only when asked.
export function componentOwners(nodes: readonly object[]): Map<object, string[]> {
  const wanted = new Set(nodes)
  const owners = new Map<object, string[]>()
  for (const root of stockFiberRoots()) {
    const stack = root.current ? [root.current] : []
    while (stack.length && owners.size < wanted.size) {
      const fiber = stack.pop()!
      const node = fiber.stateNode
      if (typeof node === 'object' && node && wanted.has(node)) {
        const names: string[] = []
        for (let owner = fiber.return; owner; owner = owner.return) {
          const tag = owner.tag
          if (tag !== 0 && tag !== 1 && tag !== 11 && tag !== 14 && tag !== 15) continue
          const name = fiberDisplayName(owner)
          if (name && name !== 'Anonymous' && names.at(-1) !== name) names.push(name)
        }
        owners.set(node, names)
      }
      if (fiber.sibling) stack.push(fiber.sibling)
      if (fiber.child) stack.push(fiber.child)
    }
  }
  return owners
}
