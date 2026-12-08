import type { AccessibilityNode } from './types'

export function describeAccessibility(
  nodes: readonly AccessibilityNode[],
  target: Omit<AccessibilityNode, 'name'> & { name?: string },
) {
  const name = target.name?.toLowerCase()
  const words = name?.match(/[\p{L}\p{N}]+/gu) ?? []
  const position =
    target.id === undefined ? -1 : nodes.findIndex(({ id }) => id === target.id)
  const candidates = nodes
    .flatMap((node, index) => {
      if (
        index === position ||
        !node.role ||
        node.role === 'InlineTextBox' ||
        (!node.name && ['generic', 'none'].includes(node.role))
      )
        return []
      const label = node.name.toLowerCase()
      const sameName = Boolean(name && label === name)
      const sharedWords = words.filter((word) => label.includes(word)).length
      const related =
        target.id !== undefined &&
        (node.parentId === target.id ||
          (target.parentId !== undefined &&
            (node.id === target.parentId || node.parentId === target.parentId)))
      const distance = position === -1 ? 0 : 1 / (1 + Math.abs(position - index))
      const score =
        Number(related) * 5 +
        Number(sameName) * 4 +
        sharedWords * 2 +
        Number(node.role === target.role) +
        Number(Boolean(node.name)) / 2 +
        distance
      return [{ node, score }]
    })
    .sort((a, b) => b.score - a.score)
  return [
    ...new Set(candidates.map(({ node }) => `${node.role} ${JSON.stringify(node.name)}`)),
  ].slice(0, 12)
}
