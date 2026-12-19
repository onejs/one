// window.matchMedia on native: the core evaluates each list against the
// environment its @media rules see (plans/one/one-v3/html-api-series-a.md row 11)

import { EventTarget } from '../../web/dom-event-target'
import { addListener, dispatchOuter, Event, hasListener } from '../../web/dom-events'
import {
  encodeCSSQueries,
  instruction,
  QueryComparison,
  QueryDomain,
  QueryFeature,
  type QueryInstruction,
} from './css-query-encode'
import { getRegisteredNativeCssCompiler } from './pcss-runtime'
import type { PeachCore } from '../../web/coreContract'

declare function require(id: string): typeof import('./dom-media-parse')

type Media = Required<Pick<PeachCore, 'mediaMatch'>>
type Handler = (event: Event) => void
type Listener = Parameters<EventTarget['addEventListener']>[1]

const watched = new Set<MediaQueryList>()

const simpleLengthMedia =
  /^\s*\(\s*(min-width|max-width|width|min-height|max-height|height)\s*:\s*([+-]?(?:\d+\.?\d*|\.\d+))(px)?\s*\)\s*$/i
const simpleKeywordMedia =
  /^\s*\(\s*(prefers-color-scheme|prefers-reduced-motion|orientation)\s*:\s*([a-z-]+)\s*\)\s*$/i

const keywordMediaValues: Record<
  string,
  { feature: QueryFeature; values: readonly string[] }
> = {
  'prefers-color-scheme': {
    feature: QueryFeature.ColorScheme,
    values: ['light', 'dark'],
  },
  'prefers-reduced-motion': {
    feature: QueryFeature.ReducedMotion,
    values: ['no-preference', 'reduce'],
  },
  orientation: { feature: QueryFeature.Orientation, values: ['landscape', 'portrait'] },
}

// fast path for single-feature media queries so startup never loads css-tree
function parseSimpleMediaQuery(
  query: string,
): { media: string; code: readonly QueryInstruction[] } | undefined {
  // an empty media query list matches all media
  if (/^[ \t\n\f\r]*$/.test(query))
    return { media: '', code: [instruction(QueryFeature.True)] }
  const lengthMatch = simpleLengthMedia.exec(query)
  if (lengthMatch) {
    const rawName = lengthMatch[1]!.toLowerCase()
    const rawValue = Number(lengthMatch[2])
    const unit = lengthMatch[3]?.toLowerCase()
    if (!Number.isFinite(rawValue) || (!unit && rawValue !== 0)) return
    const comparison = rawName.startsWith('min-')
      ? QueryComparison.GreaterEqual
      : rawName.startsWith('max-')
        ? QueryComparison.LessEqual
        : QueryComparison.Equal
    const feature = rawName.endsWith('width') ? QueryFeature.Width : QueryFeature.Height
    const formatted = unit ? `${rawValue}${unit}` : String(rawValue)
    return {
      media: `(${rawName}: ${formatted})`,
      code: [instruction(feature, comparison, rawValue)],
    }
  }
  const keywordMatch = simpleKeywordMedia.exec(query)
  if (keywordMatch) {
    const rawName = keywordMatch[1]!.toLowerCase()
    const rawValue = keywordMatch[2]!.toLowerCase()
    const spec = keywordMediaValues[rawName]
    if (!spec) return
    const ordinal = spec.values.indexOf(rawValue)
    if (ordinal < 0) return
    return {
      media: `(${rawName}: ${rawValue})`,
      code: [instruction(spec.feature, QueryComparison.Equal, ordinal)],
    }
  }
}

export class MediaQueryListEvent extends Event {
  static {
    Object.defineProperty(this, 'name', { value: 'MediaQueryListEvent' })
  }

  readonly media: string
  readonly matches: boolean
  constructor(type: string, init?: EventInit & { media?: string; matches?: boolean }) {
    super(type, init)
    this.media = init?.media ?? ''
    this.matches = !!init?.matches
  }
}

export class MediaQueryList extends EventTarget {
  readonly media: string
  #core: Media
  #query: Uint8Array
  #reported: boolean
  #handler: Handler | null = null
  #invoke = (event: Event) => this.#handler?.call(this, event)

  constructor(query: string, core: Media) {
    super()
    this.#core = core
    const parsed =
      parseSimpleMediaQuery(query) ??
      getRegisteredNativeCssCompiler()?.parseMediaQueryWithCssTree?.(query) ??
      (process.env.PEACH_RUNTIME_CSS_COMPILER === '0'
        ? { media: 'not all', code: [instruction(QueryFeature.False)] }
        : require('./dom-media-parse').parseMediaQueryWithCssTree(query))
    this.media = parsed.media
    this.#query = encodeCSSQueries([
      { domain: QueryDomain.Media, parent: 0, name: 0, code: parsed.code },
    ])
    this.#reported = this.#evaluate()
  }

  get matches() {
    return (this.#reported = this.#evaluate())
  }

  #evaluate() {
    return this.#core.mediaMatch(this.#query)
  }

  get onchange() {
    return this.#handler
  }
  set onchange(handler: Handler | null) {
    if (typeof handler !== 'function') {
      this.removeEventListener('change', this.#invoke)
      this.#handler = null
      return
    }
    if (!this.#handler) this.addEventListener('change', this.#invoke)
    this.#handler = handler
  }

  override addEventListener(
    ...[type, listener, options]: Parameters<EventTarget['addEventListener']>
  ) {
    addListener(
      this,
      type,
      listener,
      options,
      type === 'change' ? this.#listenersChanged : undefined,
    )
  }

  #listenersChanged = () => {
    if (!hasListener(this, 'change')) {
      watched.delete(this)
    } else if (!watched.has(this)) {
      this.#reported = this.#evaluate()
      watched.add(this)
    }
  }

  addListener(listener: Listener | null) {
    if (listener) this.addEventListener('change', listener)
  }
  removeListener(listener: Listener | null) {
    if (listener) this.removeEventListener('change', listener)
  }

  // the window's environment changed: a list whose result flipped fires change
  takeChange(core: Media) {
    if (core !== this.#core) return
    const matches = this.#evaluate()
    if (matches === this.#reported) return
    this.#reported = matches
    const event = new MediaQueryListEvent('change', { media: this.media, matches })
    event.isTrusted = true
    return event
  }
}

export function collectMediaChanges(core: Media) {
  const pending: [MediaQueryList, MediaQueryListEvent][] = []
  for (const list of watched) {
    const event = list.takeChange(core)
    if (event) pending.push([list, event])
  }
  return () => {
    for (const [list, event] of pending) dispatchOuter(event, list)
  }
}

// a window's matchMedia evaluates against that window's core
export function mediaMatcher(core: Media) {
  return (query: string) => new MediaQueryList(String(query), core)
}
