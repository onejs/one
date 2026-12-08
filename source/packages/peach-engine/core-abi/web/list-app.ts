import { style, styleRecord, type StyleEntry } from '@one/runtime/web/client'
import {
  EventType,
  GestureState,
  NODE_NONE,
  NodeKind,
  Observe,
  Personality,
  RecognizerKind,
  type PeachCore,
  type PeachNode,
  type PeachSurface,
  type PeachTxn,
} from '@one/runtime/web/coreContract'
import type { Kernel } from '@one/runtime/kernel/kernel'

// a list screen: rows that count their taps and
// spring the count on each, a row that adds rows above itself, all inside a
// scroll node, and a strip of images over the title, two sharing one url and
// one failing. sizes come from flex rules, never from text measurement, so
// every tier lays it out alike.
export const LIST_WIDTH = 320
export const LIST_HEIGHT = 480
const MAX_ROWS = 12
const INK = 0x111111
const ACCENT = 0x2060ff
// a portrait photo, so cover crops it in each landscape box
export const IMAGE_URL = 'image.jpg'
export const MISSING_URL = 'missing.jpg'

type Row = { box: PeachNode; count: PeachNode; taps: number }

// a label spring anchored at a tap: a spring from 12 points
// down to rest plus a decaying wiggle, reaching most of the kernel's opcodes
export function countSpring(anchorMs: number): Kernel & { output: number } {
  const op = (code: number, a = 0, b = 0, imm = 0) => [code, a, b, 0, imm] as const
  const code = [
    op(22),
    op(1, 0, 0, anchorMs),
    op(0, 0, 0, 1000),
    op(5, 1, 2),
    op(15, 3),
    op(11, 4),
    op(0, 0, 0, 100),
    op(5, 1, 6),
    op(12, 7),
    op(13, 7),
    op(0, 0, 0, 8),
    op(0, 0, 0, 2),
    op(20, 10, 11),
    op(21, 12),
    op(4, 5, 8),
    op(4, 14, 9),
    op(4, 15, 13),
    op(2, 0, 16),
  ]
  return {
    code,
    pool: [anchorMs, 12, 0, 180, 18, 1, 0, 1000, 0],
    output: code.length - 1,
  }
}

export type ListApp = {
  surface: PeachSurface
  tick(timeMs: number): void
  // row count, each row's taps, the scroll node's frame, the first row's frame, the scroll offset
  state(): number[]
  // whether both image nodes of one url share its resource, then the load and
  // failure events and the last load's intrinsic size
  images(): number[]
  // the frame time the last tapped row's count spring is anchored at
  springAnchor(): number
}

export function createListApp(core: PeachCore): ListApp {
  const surface = core.createSurface({
    personality: Personality.none,
    width: LIST_WIDTH,
    height: LIST_HEIGHT,
    scale: 2,
    safeTop: 0,
    safeRight: 0,
    safeBottom: 0,
    safeLeft: 0,
    cornerRadii: [0, 0, 0, 0],
    dark: false,
  })
  const rows: Row[] = []
  let content: PeachNode = NODE_NONE
  let add: PeachNode = NODE_NONE
  let scroll: PeachNode = NODE_NONE
  let scrollY = 0
  const resources: number[] = []
  const loads = [0, 0, 0, 0]
  let springAnchor = 0

  const set = (txn: PeachTxn, node: PeachNode, entries: StyleEntry[]) =>
    txn.setStyle(node, styleRecord(entries))
  const text = (
    txn: PeachTxn,
    parent: PeachNode,
    value: string,
    color: number,
    layout: StyleEntry[],
  ) => {
    const node = txn.create(NodeKind.text)
    set(txn, node, [
      style.number('fontSize', 20),
      style.rgb('color', color),
      style.point('height', 24),
      ...layout,
    ])
    txn.setText(node, value)
    txn.insert(parent, node, NODE_NONE)
    return node
  }
  const box = (txn: PeachTxn) => {
    const node = txn.create(NodeKind.box)
    set(txn, node, [
      style.point('height', 56),
      style.rgb('backgroundColor', 0xffffff),
      style.ordinal('flexDirection', 'row'),
      style.ordinal('alignItems', 'center'),
      style.point('paddingHorizontal', 16),
      style.point('gap', 8),
    ])
    txn.addRecognizer(node, { kind: RecognizerKind.tap })
    txn.observe(node, Observe.frame)
    return node
  }
  const addRow = (txn: PeachTxn) => {
    const row = box(txn)
    txn.insert(content, row, add)
    text(txn, row, `Row ${rows.length + 1}`, INK, [style.number('flex', 1)])
    const count = text(txn, row, '0', ACCENT, [style.point('width', 48)])
    rows.push({ box: row, count, taps: 0 })
  }
  const transact = (change: (txn: PeachTxn) => void) => {
    const txn = core.begin(surface)
    try {
      change(txn)
      txn.commit()
    } catch (error) {
      txn.abandon()
      throw error
    }
  }

  transact((txn) => {
    const screen = txn.create(NodeKind.box)
    core.setRoot(surface, screen)
    set(txn, screen, [
      style.point('width', LIST_WIDTH),
      style.point('height', LIST_HEIGHT),
      style.rgb('backgroundColor', 0xf0f0f0),
      style.point('padding', 16),
      style.point('gap', 12),
    ])
    const title = txn.create(NodeKind.text)
    set(txn, title, [
      style.number('fontSize', 28),
      style.rgb('color', INK),
      style.point('height', 36),
    ])
    txn.setText(title, 'Core list')
    txn.insert(screen, title, NODE_NONE)
    scroll = txn.create(NodeKind.scroll)
    set(txn, scroll, [style.number('flex', 1)])
    txn.observe(scroll, Observe.frame | Observe.scroll)
    txn.insert(screen, scroll, NODE_NONE)
    content = txn.create(NodeKind.box)
    set(txn, content, [style.point('gap', 12)])
    txn.insert(scroll, content, NODE_NONE)
    add = box(txn)
    txn.insert(content, add, NODE_NONE)
    text(txn, add, 'Add row', ACCENT, [style.number('flex', 1)])
    for (let index = 0; index < 3; index++) addRow(txn)
    const strip = txn.create(NodeKind.box)
    set(txn, strip, [
      style.ordinal('position', 'absolute'),
      style.point('top', 16),
      style.point('right', 16),
      style.ordinal('flexDirection', 'row'),
      style.point('gap', 8),
    ])
    txn.insert(screen, strip, NODE_NONE)
    for (const [url, width] of [
      [IMAGE_URL, 36],
      [IMAGE_URL, 72],
      [MISSING_URL, 36],
    ] as const) {
      const image = txn.create(NodeKind.image)
      set(txn, image, [
        style.point('width', width),
        style.point('height', 36),
        style.rgb('backgroundColor', 0xdddddd),
      ])
      const resource = core.resourceCreate(url)
      resources.push(resource)
      txn.setImage(image, resource)
      txn.insert(strip, image, NODE_NONE)
    }
  })
  // the committed nodes keep the images alive without the client's references
  for (const resource of resources) core.resourceRelease(resource)

  const tapped = (node: PeachNode, timeMs: number) => {
    if (node === add) {
      if (rows.length < MAX_ROWS) transact(addRow)
      return
    }
    const row = rows.find((row) => row.box === node)
    if (!row) return
    row.taps++
    transact((txn) => txn.setText(row.count, String(row.taps)))
    springAnchor = timeMs
    const spring = countSpring(timeMs)
    core.motion(row.count, spring, spring.output)
  }

  return {
    surface,
    tick(timeMs) {
      for (const event of core.drainEvents()) {
        if (event.type === EventType.gesture && event.state === GestureState.ended)
          tapped(event.node, event.timeMs)
        if (event.type === EventType.scroll) scrollY = event.offset.y
        if (event.type === EventType.resourceLoaded) {
          loads[0]++
          loads[2] = event.width
          loads[3] = event.height
        }
        if (event.type === EventType.resourceFailed) loads[1]++
      }
      core.frame(surface, timeMs)
    },
    state() {
      const first = core.nodeFrame(rows[0]!.box)
      const view = core.nodeFrame(scroll)
      return [
        rows.length,
        ...rows.map((row) => row.taps),
        view.x,
        view.y,
        view.width,
        view.height,
        first.x,
        first.y,
        first.width,
        first.height,
        scrollY,
      ]
    },
    images: () => [resources[0] === resources[1] ? 1 : 0, ...loads],
    springAnchor: () => springAnchor,
  }
}
