import { packedListRecord, readPackedListRecord } from '../core/native/list-record'
import { CssRecords, type ElementFacts } from '../core/web/css-records'
import { domListenRecord, type DomListen } from '../core/web/dom-route-record'
import { HANDLE_HIGH, handleHigh, handleLow, handleOf } from '../core/web/handle'
import {
  paragraphRecord,
  readParagraphRecord,
  readRecognizerRecord,
  readScrollRecord,
  recognizerRecord,
  scrollRecord,
} from '../core/web/input-record'
import { opCode } from '../core/web/op-code'
import { polylineRecord, readPolylineRecord } from '../core/web/polyline-record'
import { readStaticTemplate } from '../core/web/static-template'
import { sameRecord } from '../ios/container-record'
import { utf8 } from './client'
import {
  COMMIT_WORDS,
  DEFAULT_PARAGRAPH,
  NODE_NONE,
  NodeKind,
  type ParagraphProps,
  type PeachCore,
  type PeachNode,
  type PeachRecognizer,
  type PeachSurface,
  type RecognizerDesc,
  type ScrollProps,
  type PolylineProps,
} from './coreContract'

// core/bridge-commit.h
export const CommitOp = {
  create: opCode('create'),
  insert: opCode('insert'),
  release: opCode('release'),
  style: opCode('style'),
  text: opCode('text'),
  image: opCode('image'),
  scroll: opCode('scroll'),
  observe: opCode('observe'),
  addRecognizer: opCode('addRecognizer'),
  setRecognizer: opCode('setRecognizer'),
  removeRecognizer: opCode('removeRecognizer'),
  resource: opCode('resource'),
  releaseResource: opCode('releaseResource'),
  root: opCode('root'),
  paragraph: opCode('paragraph'),
  list: opCode('list'),
  listBind: opCode('listBind'),
  polyline: opCode('polyline'),
  accessibility: opCode('accessibility'),
  vector: opCode('vector'),
  cssElement: opCode('cssElement'),
  createCssNode: opCode('createCssNode'),
  cssSheet: opCode('cssSheet'),
  clearResponders: opCode('clearResponders'),
  nativeContainer: opCode('nativeContainer'),
  focus: opCode('focus'),
  interaction: opCode('interaction'),
  domListen: opCode('domListen'),
  remove: opCode('remove'),
  activityVisibility: opCode('activityVisibility'),
}

const templateOp = /* @__PURE__ */ opCode('instantiateTemplate')
// a commit hands its finished rows down in runs this long while it is still writing
const STREAM_WORDS = 2048 * COMMIT_WORDS

type TemplateDefinition = { id: number; registered: Set<PeachSurface> }
const templateIds = new WeakMap<
  PeachCore,
  { next: number; ids: WeakMap<Uint8Array, TemplateDefinition> }
>()

type CoreCommitCaps = {
  packsCssCreation: boolean
  streams: boolean
}
const coreCommitCaps = new WeakMap<PeachCore, CoreCommitCaps>()

function getCoreCommitCaps(core: PeachCore): CoreCommitCaps {
  let caps = coreCommitCaps.get(core)
  if (!caps) {
    caps = {
      packsCssCreation:
        !!core.applyCommit && core.extension('packed-css-creation-v1') === 1,
      streams: core.extension('streamed-commit-v1') === 1,
    }
    coreCommitCaps.set(core, caps)
  }
  return caps
}

// generation zero names a creation in this commit; returned handles replace it
// before react attaches refs or runs layout effects.
export class Commit {
  private words = new Uint32Array(COMMIT_WORDS * 128)
  readonly payload: CssRecords
  private used = 0
  private streamed = 0
  private lastContainer?: {
    kind: string
    offset: number
    payload: Uint8Array
    spec: Uint8Array
  }
  private nodes = 0
  private recognizers = 0
  private resources = 0
  private responders: PeachNode[] = []
  private templateDefinitions?: Set<TemplateDefinition>
  private result: Uint32Array = new Uint32Array()
  readonly packsCssCreation: boolean
  private readonly streams: boolean

  constructor(
    private core: PeachCore,
    private surface: PeachSurface,
  ) {
    this.payload = new CssRecords(core, surface)
    const caps = getCoreCommitCaps(core)
    this.packsCssCreation = caps.packsCssCreation
    this.streams = caps.streams
  }

  private append(
    op: number,
    node = 0,
    a = 0,
    sibling = 0,
    before = 0,
    bytes?: Uint8Array | string,
    value = 0,
  ) {
    const offset = bytes === undefined ? 0 : this.payload.append(bytes)
    const length = bytes === undefined ? 0 : this.payload.length - offset
    this.writeCommand(op, node, a, sibling, before, offset, length, value)
  }

  private writeCommand(
    op: number,
    node: number,
    a: number,
    sibling: number,
    before: number,
    offset: number,
    length: number,
    value: number,
  ) {
    const row = this.used
    if (row - this.streamed >= STREAM_WORDS) {
      if (this.streams)
        this.core.applyCommit?.(
          this.surface,
          this.words.subarray(this.streamed, row),
          this.payload.data(),
          0,
        )
      this.streamed = row
    }
    const next = row + COMMIT_WORDS
    if (next > this.words.length) {
      const grown = new Uint32Array(this.words.length * 2)
      grown.set(this.words)
      this.words = grown
    }
    const words = this.words
    words[row] = op
    if (node < 0) {
      words[row + 1] = -node
      words[row + 2] = 0
    } else if (node === 0) {
      words[row + 1] = 0
      words[row + 2] = 0
    } else {
      words[row + 1] = node
      words[row + 2] = node / HANDLE_HIGH
    }
    if (a < 0) {
      words[row + 3] = -a
      words[row + 4] = 0
    } else if (a === 0) {
      words[row + 3] = 0
      words[row + 4] = 0
    } else {
      words[row + 3] = a
      words[row + 4] = a / HANDLE_HIGH
    }
    if (sibling < 0) {
      words[row + 5] = -sibling
      words[row + 6] = 0
    } else if (sibling === 0) {
      words[row + 5] = 0
      words[row + 6] = 0
    } else {
      words[row + 5] = sibling
      words[row + 6] = sibling / HANDLE_HIGH
    }
    if (before < 0) {
      words[row + 7] = -before
      words[row + 8] = 0
    } else if (before === 0) {
      words[row + 7] = 0
      words[row + 8] = 0
    } else {
      words[row + 7] = before
      words[row + 8] = before / HANDLE_HIGH
    }
    words[row + 9] = offset
    words[row + 10] = length
    words[row + 11] = value
    this.used = next
  }
  create(kind: NodeKind, detached = false) {
    const node = -++this.nodes
    this.append(CommitOp.create, node, detached ? 1 : 0, 0, 0, undefined, kind)
    return node
  }
  createCssNode(
    kind: NodeKind,
    tag: string,
    facts: ElementFacts,
    text: string | undefined,
    parent: PeachNode,
    previous: PeachNode,
    simpleOnly = true,
  ) {
    const node = -++this.nodes
    const css = this.payload.freshElement(tag, facts, simpleOnly)
    const textAt = text === undefined ? 0 : this.payload.append(text)
    const row = this.used
    this.writeCommand(
      CommitOp.createCssNode,
      node,
      parent,
      previous,
      0,
      css.offset,
      css.length,
      kind,
    )
    this.words[row + 7] = textAt
    this.words[row + 8] = text === undefined ? 0 : this.payload.length - textAt + 1
    return node
  }
  remove(node: PeachNode, retiring = false) {
    this.append(CommitOp.remove, node, retiring ? 1 : 0)
  }
  instantiateTemplate(bytes: Uint8Array, count: number) {
    let core = templateIds.get(this.core)
    if (!core) templateIds.set(this.core, (core = { next: 0, ids: new WeakMap() }))
    let definition = core.ids.get(bytes)
    if (!definition) {
      definition = { id: ++core.next, registered: new Set() }
      core.ids.set(bytes, definition)
    }
    const first = -(this.nodes + 1)
    this.nodes += count
    const define =
      !definition.registered.has(this.surface) &&
      !this.templateDefinitions?.has(definition)
    this.append(templateOp, first, definition.id, 0, 0, define ? bytes : undefined, count)
    if (define) (this.templateDefinitions ??= new Set()).add(definition)
    return first
  }
  insert(parent: PeachNode, node: PeachNode, before: PeachNode, sibling: PeachNode) {
    this.append(CommitOp.insert, node, parent, sibling, before)
  }
  release(node: PeachNode) {
    this.append(CommitOp.release, node)
  }
  setActivityVisibility(node: PeachNode, hidden: boolean) {
    this.append(CommitOp.activityVisibility, node, 0, 0, 0, undefined, Number(hidden))
  }
  setStyle(node: PeachNode, bytes: Uint8Array, replace = false) {
    this.append(CommitOp.style, node, 0, 0, 0, bytes, Number(replace))
  }
  appendCss(node: PeachNode, offset: number) {
    const length = this.payload.length - offset
    this.writeCommand(CommitOp.cssElement, node, 0, 0, 0, offset, length, 0)
  }
  setCssElement(
    node: PeachNode,
    tag: string,
    next: ElementFacts,
    prior?: ElementFacts,
    virtual = false,
    svgReference?: number,
  ) {
    const offset = this.payload.element(tag, next, prior, virtual, svgReference, node < 0)
    if (offset !== undefined) this.appendCss(node, offset)
  }
  setCssInline(node: PeachNode, style: object) {
    this.appendCss(node, this.payload.inline(style))
  }
  setCssInlineSuffix(
    node: PeachNode,
    style: Readonly<Record<string, string>>,
    keys: readonly string[],
    retained: number,
  ) {
    this.appendCss(node, this.payload.inlineSuffix(style, keys, retained))
  }
  placeCssSvg(node: PeachNode, reference: number, parent: number, order: number) {
    this.appendCss(node, this.payload.svgPlacement(reference, parent, order))
  }
  setCssSheet(op: number, id: number, position: number, bytes?: Uint8Array) {
    this.append(CommitOp.cssSheet, 0, id, 0, position >>> 0, bytes, op)
  }
  setVector(node: PeachNode, bytes: Uint8Array) {
    this.append(CommitOp.vector, node, 0, 0, 0, bytes)
  }
  setText(node: PeachNode, text: string) {
    this.append(CommitOp.text, node, 0, 0, 0, text)
  }
  setAccessibility(node: PeachNode, record: Uint8Array) {
    this.append(CommitOp.accessibility, node, 0, 0, 0, record)
  }
  setInteraction(node: PeachNode, id: string, ignore: boolean) {
    this.append(CommitOp.interaction, node, 0, 0, 0, id || undefined, ignore ? 1 : 0)
  }
  setPolyline(node: PeachNode, line: PolylineProps | null) {
    this.append(CommitOp.polyline, node, 0, 0, 0, polylineRecord(line))
  }
  setParagraph(node: PeachNode, props: ParagraphProps) {
    this.append(
      CommitOp.paragraph,
      node,
      0,
      0,
      0,
      paragraphRecord(props),
      props === DEFAULT_PARAGRAPH ? 1 : 0,
    )
  }
  setImage(node: PeachNode, resource: number) {
    this.append(CommitOp.image, node, resource < 0 ? resource : handleOf(resource, 1))
  }
  setScroll(node: PeachNode, props: ScrollProps) {
    this.append(CommitOp.scroll, node, 0, 0, 0, scrollRecord(props))
  }
  setList(node: PeachNode, props: Parameters<typeof packedListRecord>[0]) {
    this.append(CommitOp.list, node, 0, 0, 0, packedListRecord(props))
  }
  bindList(node: PeachNode, index: number) {
    this.append(CommitOp.listBind, node, 0, 0, 0, undefined, index)
  }
  transitionListRow(node: PeachNode, flags: number, data: Uint8Array) {
    this.append(CommitOp.listBind, node, 0, 0, 0, data, flags)
  }
  observe(node: PeachNode, bits: number) {
    this.append(CommitOp.observe, node, 0, 0, 0, undefined, bits)
  }
  // peach_core_dom_route.h: the node's handlers and the element its events
  // propagate to when that is not its scene parent
  setDomListen(node: PeachNode, parent: PeachNode, flags: number, listen: DomListen) {
    this.append(CommitOp.domListen, node, parent, 0, 0, domListenRecord(listen), flags)
  }
  setFocus(node: PeachNode, flags: number, tabIndex: number) {
    this.append(CommitOp.focus, node, 0, 0, 0, undefined, flags)
    this.words[this.used - COMMIT_WORDS + 3] = tabIndex >>> 0
  }
  addRecognizer(node: PeachNode, desc: RecognizerDesc) {
    const recognizer = -++this.recognizers
    this.append(CommitOp.addRecognizer, node, recognizer, 0, 0, recognizerRecord(desc))
    return recognizer
  }
  setRecognizer(recognizer: PeachRecognizer, desc: RecognizerDesc) {
    this.append(CommitOp.setRecognizer, recognizer, 0, 0, 0, recognizerRecord(desc))
  }
  removeRecognizer(recognizer: PeachRecognizer) {
    this.append(CommitOp.removeRecognizer, recognizer)
  }
  clearResponder(node: PeachNode) {
    this.responders.push(node)
  }
  setNativeContainer(node: PeachNode, kind: string, spec: Uint8Array) {
    if (typeof spec === 'string') spec = utf8(spec)
    // append copies the record, so the next control can reuse its buffer even when the spec changes.
    let record = this.lastContainer
    if (!record || record.kind !== kind || record.spec.length !== spec.length) {
      const name = utf8(kind)
      const payload = new Uint8Array(name.length + spec.length)
      payload.set(name)
      record = { kind, payload, spec: payload.subarray(name.length), offset: -1 }
      this.lastContainer = record
    }
    if (record.offset < 0 || !sameRecord(record.spec, spec)) {
      record.spec.set(spec)
      record.offset = this.payload.append(record.payload)
    }
    const { offset, payload } = record
    const length = payload.length
    const nameLength = length - spec.length
    this.writeCommand(CommitOp.nativeContainer, node, 0, 0, 0, offset, length, nameLength)
  }
  resourceCreate(url: string) {
    const resource = -++this.resources
    this.append(CommitOp.resource, 0, 0, 0, 0, url, -resource)
    return resource
  }
  resourceRelease(resource: number) {
    this.append(CommitOp.releaseResource, resource < 0 ? resource : handleOf(resource, 1))
  }
  setRoot(node: PeachNode) {
    this.append(CommitOp.root, node)
  }
  commit() {
    this.lastContainer = undefined
    if (this.responders.length) {
      const handles = BigUint64Array.from(this.responders, (node) => BigInt(node))
      this.append(CommitOp.clearResponders, 0, 0, 0, 0, new Uint8Array(handles.buffer))
    }
    if (!this.used) return
    const words = this.words.subarray(0, this.used)
    const payload = this.payload.data()
    this.result = this.core.applyCommit
      ? this.core.applyCommit(
          this.surface,
          words,
          payload,
          3 + 2 * (this.nodes + this.recognizers) + this.resources,
        )
      : replayCommit(this.core, this.surface, words, payload)
    this.payload.commitClasses()
    this.templateDefinitions?.forEach(({ registered }) => registered.add(this.surface))
  }
  reset() {
    this.used = 0
    this.streamed = 0
    this.payload.reset()
    this.lastContainer = undefined
    this.nodes = 0
    this.recognizers = 0
    this.resources = 0
    this.responders.length = 0
    this.templateDefinitions?.clear()
  }
  node(handle: PeachNode): PeachNode {
    return this.resolve(handle, 3)
  }
  recognizer(handle: PeachRecognizer): PeachRecognizer {
    return this.resolve(handle, 3 + this.result[0]! * 2)
  }
  resource(handle: number) {
    return handle < 0
      ? this.result[3 + this.result[0]! * 2 + this.result[1]! * 2 - handle - 1]!
      : handle
  }
  private resolve(handle: number, offset: number) {
    if (handle >= 0) return handle
    const at = offset + (-handle - 1) * 2
    return handleOf(this.result[at]!, this.result[at + 1]!)
  }
}

type ReplayedTemplate = {
  bytes: Uint8Array
  nodes: ReturnType<typeof readStaticTemplate>
}
const replayTemplates = new WeakMap<
  PeachCore,
  Map<PeachSurface, Map<number, ReplayedTemplate>>
>()

// the DOM adapter replays the records through its transaction API.
function replayCommit(
  core: PeachCore,
  surface: PeachSurface,
  commands: Uint32Array,
  payload: Uint8Array,
): Uint32Array {
  const txn = core.begin(surface)
  const nodes: number[] = [],
    recognizers: number[] = [],
    resources: number[] = []
  const releases: number[] = []
  let definitions: Map<number, ReplayedTemplate> | undefined
  let surfaces = replayTemplates.get(core)
  const registered = surfaces?.get(surface)
  const template = (id: number) => definitions?.get(id) ?? registered?.get(id)
  const resolve = (value: number) => {
    if (value === 0 || handleHigh(value)) return value
    const created = recognizers[value - 1]
    if (created === undefined) throw new Error('unknown recognizer in commit')
    return created
  }
  const decoder = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true })
  const handle = (lo: number, hi: number, created: readonly number[]) =>
    hi ? handleOf(lo, hi) : lo ? created[lo - 1]! : 0
  const resource = (lo: number, hi: number) => (hi ? lo : resources[lo - 1]!)
  try {
    for (let at = 0; at < commands.length; at += COMMIT_WORDS) {
      const row = commands.subarray(at, at + COMMIT_WORDS)
      if (row[0] === CommitOp.create)
        nodes.push(txn.create(Object.values(NodeKind)[row[11]!]!))
      else if (row[0] === templateOp) {
        const id = row[3]!
        if (row[10]) {
          const bytes = payload.subarray(row[9], row[9]! + row[10])
          const previous = template(id)
          if (previous) {
            if (!sameRecord(bytes, previous.bytes))
              throw new Error('conflicting static template')
          } else {
            const saved = bytes.slice()
            ;(definitions ??= new Map()).set(id, {
              bytes: saved,
              nodes: readStaticTemplate(saved, row[11]!),
            })
          }
        }
        const record = template(id)?.nodes
        if (!record || record.length !== row[11] || row[1] !== nodes.length + 1)
          throw new Error('invalid static template')
        for (const { text } of record)
          nodes.push(txn.create(text ? NodeKind.text : NodeKind.box))
      } else if (row[0] === CommitOp.resource)
        resources.push(
          core.resourceCreate(
            decoder.decode(payload.subarray(row[9], row[9]! + row[10]!)),
          ),
        )
    }
    for (let at = 0; at < commands.length; at += COMMIT_WORDS) {
      const row = commands.subarray(at, at + COMMIT_WORDS)
      if (row[0] !== CommitOp.addRecognizer) continue
      const bytes = payload.subarray(row[9], row[9]! + row[10]!)
      recognizers.push(
        txn.addRecognizer(
          handle(row[1]!, row[2]!, nodes),
          readRecognizerRecord(bytes, resolve, false),
        ),
      )
    }
    for (let at = 0; at < commands.length; at += COMMIT_WORDS) {
      const row = commands.subarray(at, at + COMMIT_WORDS)
      const bytes = payload.subarray(row[9], row[9]! + row[10]!)
      const node = () => handle(row[1]!, row[2]!, nodes)
      switch (row[0]) {
        case CommitOp.create:
          if (row[3]) throw new Error('Detached scene roots require a native One commit')
          break
        case CommitOp.remove:
          txn.remove(node())
          break
        case templateOp: {
          if (!txn.setCssElement) throw new Error('native CSS is unavailable')
          const start = row[1]! - 1
          const record = template(row[3]!)!.nodes
          for (const [index, { parent, css, text }] of record.entries()) {
            const target = nodes[start + index]!
            txn.setCssElement(target, css)
            if (text) txn.setText(target, decoder.decode(text))
            if (parent) txn.insert(nodes[start + parent - 1]!, target, NODE_NONE)
          }
          break
        }
        case CommitOp.insert:
          txn.insert(
            handle(row[3]!, row[4]!, nodes),
            node(),
            handle(row[7]!, row[8]!, nodes),
          )
          break
        case CommitOp.release:
          txn.release(node())
          break
        case CommitOp.style:
          txn.setStyle(node(), bytes, row[11] === 1)
          break
        case CommitOp.cssElement:
          if (!txn.setCssElement) throw new Error('native CSS is unavailable')
          txn.setCssElement(node(), bytes)
          break
        case CommitOp.cssSheet:
          if (!txn.setCssSheet) throw new Error('native CSS is unavailable')
          txn.setCssSheet(row[11]!, row[3]!, row[7]! | 0, bytes)
          break
        case CommitOp.vector:
          txn.setVector(node(), bytes)
          break
        case CommitOp.text:
          txn.setText(node(), decoder.decode(bytes))
          break
        case CommitOp.accessibility:
          txn.setAccessibility(node(), bytes)
          break
        case CommitOp.polyline:
          txn.setPolyline(node(), readPolylineRecord(bytes))
          break
        case CommitOp.paragraph:
          txn.setParagraph(
            node(),
            row[11] === 1 ? DEFAULT_PARAGRAPH : readParagraphRecord(bytes),
          )
          break
        case CommitOp.image:
          txn.setImage(node(), resource(row[3]!, row[4]!))
          break
        case CommitOp.scroll:
          txn.setScroll(node(), readScrollRecord(bytes))
          break
        case CommitOp.list:
          txn.setList(node(), readPackedListRecord(bytes))
          break
        case CommitOp.listBind:
          txn.bindList(node(), row[11]!)
          break
        case CommitOp.observe:
          txn.observe(node(), row[11]!)
          break
        case CommitOp.focus:
          txn.setFocus?.(node(), row[11]!, row[3]! | 0)
          break
        case CommitOp.interaction:
          txn.setInteraction?.(node(), decoder.decode(bytes), row[11] === 1)
          break
        case CommitOp.addRecognizer:
          txn.setRecognizer(
            handle(row[3]!, row[4]!, recognizers),
            readRecognizerRecord(bytes, resolve),
          )
          break
        case CommitOp.setRecognizer:
          txn.setRecognizer(
            handle(row[1]!, row[2]!, recognizers),
            readRecognizerRecord(bytes, resolve),
          )
          break
        case CommitOp.removeRecognizer:
          txn.removeRecognizer(handle(row[1]!, row[2]!, recognizers))
          break
        case CommitOp.clearResponders:
          break
        case CommitOp.resource:
          break
        case CommitOp.releaseResource:
          releases.push(resource(row[1]!, row[2]!))
          break
        case CommitOp.root:
          core.setRoot(surface, node())
          break
        default:
          throw new Error('unknown commit operation')
      }
    }
    txn.commit()
  } catch (error) {
    txn.abandon()
    for (const resource of resources) core.resourceRelease(resource)
    throw error
  }
  if (definitions) {
    if (registered) {
      for (const [id, record] of definitions) registered.set(id, record)
    } else {
      if (!surfaces) replayTemplates.set(core, (surfaces = new Map()))
      surfaces.set(surface, definitions)
    }
  }
  for (const resource of releases) core.resourceRelease(resource)
  const result = new Uint32Array(
    3 + nodes.length * 2 + recognizers.length * 2 + resources.length,
  )
  result.set([nodes.length, recognizers.length, resources.length])
  let at = 3
  for (const handle of [...nodes, ...recognizers]) {
    result[at++] = handleLow(handle)
    result[at++] = handleHigh(handle)
  }
  result.set(resources, at)
  return result
}
