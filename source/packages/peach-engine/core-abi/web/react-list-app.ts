import { style, type StyleEntry } from '@one/runtime/web/client'
import {
  GestureState,
  Observe,
  Personality,
  RecognizerKind,
  type PeachCore,
  type PeachHtmlGeometry,
  type PeachGestureEvent,
  type PeachResourceEvent,
  type PeachScrollEvent,
  type RecognizerDesc,
} from '@one/runtime/web/coreContract'
import {
  Box,
  createRoot,
  Image,
  ScrollView,
  Text,
  type PeachInstance,
} from '@one/runtime/web/react-client'
import { createElement as h, useLayoutEffect, useState } from 'react'
import { IMAGE_URL, LIST_HEIGHT, LIST_WIDTH, MISSING_URL, type ListApp } from './list-app'

// list-app.ts written as React components over the same core: the same
// screen, taps and images, so its state matches the imperative app's on
// every tier
const MAX_ROWS = 12
const INK = 0x111111
const ACCENT = 0x2060ff
const TAP: RecognizerDesc = { kind: RecognizerKind.tap }

const label = (color: number, layout: StyleEntry[]) => [
  style.number('fontSize', 20),
  style.rgb('color', color),
  style.point('height', 24),
  ...layout,
]
const ROW = [
  style.point('height', 56),
  style.rgb('backgroundColor', 0xffffff),
  style.ordinal('flexDirection', 'row'),
  style.ordinal('alignItems', 'center'),
  style.point('paddingHorizontal', 16),
  style.point('gap', 8),
]
const ROW_LABEL = label(INK, [style.number('flex', 1)])
const ADD_LABEL = label(ACCENT, [style.number('flex', 1)])
const COUNT = label(ACCENT, [style.point('width', 48)])
const SCREEN = [
  style.point('width', LIST_WIDTH),
  style.point('height', LIST_HEIGHT),
  style.rgb('backgroundColor', 0xf0f0f0),
  style.point('padding', 16),
  style.point('gap', 12),
]
const TITLE = [
  style.number('fontSize', 28),
  style.rgb('color', INK),
  style.point('height', 36),
]
const SCROLL = [style.number('flex', 1)]
const CONTENT = [style.point('gap', 12)]
const STRIP = [
  style.ordinal('position', 'absolute'),
  style.point('top', 16),
  style.point('right', 16),
  style.ordinal('flexDirection', 'row'),
  style.point('gap', 8),
]
const IMAGES = (
  [
    [IMAGE_URL, 36],
    [IMAGE_URL, 72],
    [MISSING_URL, 36],
  ] as const
).map(([source, width]) => ({
  source,
  style: [
    style.point('width', width),
    style.point('height', 36),
    style.rgb('backgroundColor', 0xdddddd),
  ],
}))

type Model = {
  taps: number[]
  first: PeachInstance | null
  scroll: PeachInstance | null
  images: (PeachInstance | null)[]
  scrollY: number
  loads: number[]
  springAnchor: number
}

// what the screen reports to the app object around it
type Report = {
  taps(taps: number[]): void
  first(instance: PeachInstance | null): void
  scroll(instance: PeachInstance | null): void
  image(index: number, instance: PeachInstance | null): void
  scrolled(event: PeachScrollEvent): void
  loaded(event: PeachResourceEvent): void
  failed(): void
  spring(timeMs: number): void
}

const ended =
  (handler: (event: PeachGestureEvent) => void) => (event: PeachGestureEvent) => {
    if (event.state === GestureState.ended) handler(event)
  }

function List({ report }: { report: Report }) {
  const [taps, setTaps] = useState([0, 0, 0])
  useLayoutEffect(() => report.taps(taps), [report, taps])
  const rows = taps.map((count, index) =>
    h(Box, {
      key: index,
      ref: index === 0 ? report.first : undefined,
      style: ROW,
      recognizer: TAP,
      observe: Observe.frame,
      onGesture: ended((event) => {
        report.spring(event.timeMs)
        setTaps((all) => all.map((value, at) => (at === index ? value + 1 : value)))
      }),
      children: [
        h(Text, { key: 'label', style: ROW_LABEL, children: `Row ${index + 1}` }),
        h(Text, { key: 'count', style: COUNT, children: String(count) }),
      ],
    }),
  )
  const add = h(Box, {
    key: 'add',
    style: ROW,
    recognizer: TAP,
    observe: Observe.frame,
    onGesture: ended(() => setTaps((all) => (all.length < MAX_ROWS ? [...all, 0] : all))),
    children: h(Text, { style: ADD_LABEL, children: 'Add row' }),
  })
  return h(Box, {
    style: SCREEN,
    children: [
      h(Text, { key: 'title', style: TITLE, children: 'Core list' }),
      h(ScrollView, {
        key: 'scroll',
        ref: report.scroll,
        style: SCROLL,
        observe: Observe.frame,
        onScroll: report.scrolled,
        children: h(Box, { style: CONTENT, children: [...rows, add] }),
      }),
      h(Box, {
        key: 'strip',
        style: STRIP,
        children: IMAGES.map((image, index) =>
          h(Image, {
            key: index,
            ref: (instance: PeachInstance | null) => report.image(index, instance),
            style: image.style,
            source: image.source,
            onLoad: report.loaded,
            onError: report.failed,
          }),
        ),
      }),
    ],
  })
}

export function createReactListApp(core: PeachCore & PeachHtmlGeometry): ListApp {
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
  const model: Model = {
    taps: [],
    first: null,
    scroll: null,
    images: [],
    scrollY: 0,
    loads: [0, 0, 0, 0],
    springAnchor: 0,
  }
  const root = createRoot(core, surface)
  const report: Report = {
    taps: (taps) => void (model.taps = taps),
    first: (instance) => void (model.first = instance),
    scroll: (instance) => void (model.scroll = instance),
    image: (index, instance) => void (model.images[index] = instance),
    scrolled: (event) => void (model.scrollY = event.offset.y),
    loaded(event) {
      model.loads[0]!++
      model.loads[2] = event.width
      model.loads[3] = event.height
    },
    failed: () => void model.loads[1]!++,
    spring: (timeMs) => void (model.springAnchor = timeMs),
  }
  root.render(h(List, { report }))
  const frame = (instance: PeachInstance | null) => {
    if (!instance) throw new Error('the list has not committed')
    return core.nodeFrame(instance.node)
  }
  return {
    surface,
    tick(timeMs) {
      root.dispatch(core.drainEvents())
      core.frame(surface, timeMs)
    },
    state() {
      const first = frame(model.first)
      const view = frame(model.scroll)
      return [
        model.taps.length,
        ...model.taps,
        view.x,
        view.y,
        view.width,
        view.height,
        first.x,
        first.y,
        first.width,
        first.height,
        model.scrollY,
      ]
    },
    images: () => [
      model.images[0]?.resource === model.images[1]?.resource ? 1 : 0,
      ...model.loads,
    ],
    springAnchor: () => model.springAnchor,
  }
}
