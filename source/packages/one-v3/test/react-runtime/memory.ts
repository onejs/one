import type { HostProps, MutationHost } from '../../src/react-runtime/hostContract'

type Parent = {
  children: MemoryNode[]
}

type MemoryNode = Parent & {
  parent: Parent | null
  type: string
  props: HostProps
  text: string
  hidden: boolean
}

export type MemoryContainer = Parent & {
  commits: number
  notify: (() => void) | null
}

function insert(parent: Parent, child: MemoryNode, before?: MemoryNode) {
  if (child.parent) remove(child.parent, child)
  const index =
    before === undefined ? parent.children.length : parent.children.indexOf(before)
  if (index < 0) throw new Error('insertion anchor is outside its parent')
  parent.children.splice(index, 0, child)
  child.parent = parent
}

function remove(parent: Parent, child: MemoryNode) {
  const index = parent.children.indexOf(child)
  if (index < 0) throw new Error('removed node is outside its parent')
  parent.children.splice(index, 1)
  child.parent = null
}

const context = {}
export const memoryHost = {
  isContainer(input): input is MemoryContainer {
    return (
      typeof input === 'object' &&
      input !== null &&
      'commits' in input &&
      typeof input.commits === 'number' &&
      'children' in input &&
      Array.isArray(input.children)
    )
  },
  getRootHostContext: () => context,
  getChildHostContext: () => context,
  createInstance: (type, props) => ({
    type,
    props,
    text: '',
    children: [],
    parent: null,
    hidden: false,
  }),
  createTextInstance: (text) => ({
    type: '#text',
    props: {},
    text,
    children: [],
    parent: null,
    hidden: false,
  }),
  shouldSetTextContent: () => false,
  resetTextContent: (node) => {
    node.text = ''
  },
  getPublicInstance: (node) => node,
  commitMount() {},
  commitUpdate(node, _type, _previous, props) {
    node.props = props
  },
  commitTextUpdate(node, _previous, text) {
    node.text = text
  },
  appendInitialChild: insert,
  appendChild: insert,
  insertBefore: insert,
  removeChild: remove,
  removeChildren(parent, children) {
    for (const child of children) remove(parent, child)
  },
  appendChildToContainer: insert,
  insertInContainerBefore: insert,
  removeChildFromContainer: remove,
  prepareForCommit: () => null,
  resetAfterCommit(container) {
    container.commits++
    container.notify?.()
  },
  hideTextInstance(node) {
    node.hidden = true
  },
  unhideTextInstance(node) {
    node.hidden = false
  },
  hideInstance(node) {
    node.hidden = true
  },
  unhideInstance(node) {
    node.hidden = false
  },
} satisfies MutationHost<MemoryNode, MemoryContainer, object>

export function memoryContainer(): MemoryContainer {
  return { children: [], commits: 0, notify: null }
}

export function textContent(parent: Parent): string {
  let text = ''
  for (const child of parent.children)
    if (!child.hidden) text += child.text + textContent(child)
  return text
}
