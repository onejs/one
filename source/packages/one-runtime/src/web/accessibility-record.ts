import { writeUtf8 } from './client'
import {
  AccessibilityFlag,
  AccessibilityRelations,
  AccessibilityTokens,
  PeachError,
  PeachStatus,
  type AccessibilityProps,
} from './coreContract'

const EXTENDED = 0x80000000
const SEMANTIC = 0x40000000
const PROPS_FLAGS = 0x3fffff
const EXTENSION_BYTES = 80
const SEMANTIC_BYTES = 120
const BOOLEAN_STATES = [
  'disabled',
  'selected',
  'required',
  'invalid',
  'readOnly',
  'multiselectable',
  'atomic',
  'busy',
] as const
const LIVE_OFF = 1 << 16
const HAS_LABEL_FOR = 1 << 17
const HTML_LABEL_SHIFT = 18
// each state's shift in the states word
const STATES = { pressed: 0, current: 2, hasPopup: 5, orientation: 8 } as const
const REQUIRED = 1 << 10
const INVALID = 1 << 11

export function accessibilityRecord(props: AccessibilityProps = {}) {
  const strings = [
    props.label ?? '',
    props.hint ?? '',
    props.value ?? '',
    props.identifier ?? '',
  ]
  for (const action of props.actions ?? [])
    strings.push(action.name, action.label ?? action.name)
  const related = [props.order, ...AccessibilityRelations.map((key) => props[key])]
  const idCount = related.reduce((count, list) => count + (list?.length ?? 0), 0)
  const states =
    (AccessibilityTokens.pressed.indexOf(props.pressed ?? '') << STATES.pressed) |
    (AccessibilityTokens.current.indexOf(props.current ?? '') << STATES.current) |
    (AccessibilityTokens.hasPopup.indexOf(props.hasPopup ?? '') << STATES.hasPopup) |
    (AccessibilityTokens.orientation.indexOf(props.orientation ?? '') <<
      STATES.orientation) |
    (props.required ? REQUIRED : 0) |
    (props.invalid ? INVALID : 0)
  const semantic =
    props.semanticRole !== undefined ||
    props.htmlLabel !== undefined ||
    props.setSize !== undefined ||
    props.positionInSet !== undefined ||
    props.relevant !== undefined ||
    props.liveOff === true ||
    related.slice(4).some((list) => list?.length) ||
    BOOLEAN_STATES.some((key) => props[key] !== undefined)
  const extended =
    semantic ||
    props.language !== undefined ||
    props.largeContentTitle !== undefined ||
    props.nativeID !== undefined ||
    props.range !== undefined ||
    states !== 0 ||
    props.level !== undefined ||
    idCount > 0
  if (extended)
    strings.push(
      props.language ?? '',
      props.largeContentTitle ?? '',
      props.nativeID ?? '',
    )
  const actionCount = props.actions?.length ?? 0
  const base = 48 + actionCount * 16
  const orderOffset = base + (semantic ? SEMANTIC_BYTES : EXTENSION_BYTES)
  const header = extended ? orderOffset + idCount * 8 : base
  let capacity = header
  for (const text of strings) capacity += text.length * 3
  if (semantic)
    capacity += ((props.semanticRole?.length ?? 0) + (props.labelFor?.length ?? 0)) * 3
  if (idCount)
    for (const list of related) if (list) for (const id of list) capacity += id.length * 3
  const bytes = new Uint8Array(capacity)
  const view = new DataView(bytes.buffer)
  view.setUint32(
    0,
    (props.flags ?? 0) | (extended ? EXTENDED : 0) | (semantic ? SEMANTIC : 0),
    true,
  )
  view.setUint32(4, props.role ?? 0, true)
  view.setUint32(8, props.container ?? 0, true)
  view.setUint32(12, actionCount, true)
  let at = header
  const writeString = (offset: number, text: string) => {
    view.setUint32(offset, at, true)
    const length = writeUtf8(text, bytes, at)
    view.setUint32(offset + 4, length, true)
    at += length
  }
  strings.forEach((text, index) => writeString(16 + index * 8, text))
  if (extended) {
    view.setUint32(base + 28, props.order?.length ?? 0, true)
    view.setUint32(base + 56, states, true)
    view.setUint32(base + 60, props.level ?? 0, true)
    for (let index = 1; index <= 3; index++)
      view.setUint32(base + 60 + index * 4, related[index]?.length ?? 0, true)
    if (semantic) {
      let booleans =
        (props.liveOff ? LIVE_OFF : 0) |
        (props.labelFor !== undefined ? HAS_LABEL_FOR : 0) |
        (AccessibilityTokens.htmlLabel.indexOf(props.htmlLabel ?? '') << HTML_LABEL_SHIFT)
      BOOLEAN_STATES.forEach((key, index) => {
        const value = props[key]
        if (value !== undefined) booleans |= (value ? 2 : 1) << (index * 2)
      })
      view.setUint32(base + 76, booleans, true)
      writeString(base + 80, props.semanticRole ?? '')
      view.setInt32(base + 88, props.setSize ?? 0, true)
      view.setUint32(base + 92, props.positionInSet ?? 0, true)
      for (let index = 4; index < related.length; index++)
        view.setUint32(base + 80 + index * 4, related[index]?.length ?? 0, true)
      view.setUint32(base + 108, props.relevant ?? 0, true)
      writeString(base + 112, props.labelFor ?? '')
    }
    let offset = orderOffset
    for (const list of related)
      if (list)
        for (const id of list) {
          writeString(offset, id)
          offset += 8
        }
  }
  if (extended && props.range) {
    view.setUint32(base + 24, 1, true)
    props.range.forEach((value, index) =>
      view.setFloat64(base + 32 + index * 8, value, true),
    )
  }
  return at === bytes.length ? bytes : bytes.subarray(0, at)
}

export function readAccessibilityRecord(bytes: Uint8Array): AccessibilityProps {
  const fail = (): never => {
    throw new PeachError(PeachStatus.invalid, 'invalid accessibility record')
  }
  if (bytes.length < 48) fail()
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  const count = view.getUint32(12, true)
  const base = 48 + count * 16
  const flags = view.getUint32(0, true)
  const extended = (flags & EXTENDED) !== 0
  const semantic = (flags & SEMANTIC) !== 0
  const orderOffset = base + (semantic ? SEMANTIC_BYTES : EXTENSION_BYTES)
  if (
    (extended ? orderOffset : base) > bytes.length ||
    (flags & ~(EXTENDED | SEMANTIC | PROPS_FLAGS)) !== 0 ||
    (semantic && !extended) ||
    view.getUint32(4, true) > 16 ||
    view.getUint32(8, true) > 4
  )
    fail()
  const orderCount = extended ? view.getUint32(base + 28, true) : 0
  const relatedCounts = AccessibilityRelations.map((_, index) =>
    index < 3
      ? extended
        ? view.getUint32(base + 64 + index * 4, true)
        : 0
      : semantic
        ? view.getUint32(base + 84 + index * 4, true)
        : 0,
  )
  const idCount = relatedCounts.reduce((sum, count) => sum + count, orderCount)
  const header = extended ? orderOffset + idCount * 8 : base
  if (header > bytes.length) fail()
  const states = extended ? view.getUint32(base + 56, true) : 0
  const level = extended ? view.getUint32(base + 60, true) : 0
  const hasRange = extended ? view.getUint32(base + 24, true) : 0
  if (hasRange > 1) fail()
  const range = hasRange
    ? ([
        view.getFloat64(base + 32, true),
        view.getFloat64(base + 40, true),
        view.getFloat64(base + 48, true),
      ] satisfies NonNullable<AccessibilityProps['range']>)
    : undefined
  if (range?.some((value) => !Number.isFinite(value))) fail()
  const decoder = new TextDecoder('utf-8', { fatal: true })
  const readString = (at: number) => {
    const offset = view.getUint32(at, true),
      length = view.getUint32(at + 4, true)
    if (offset < header || offset > bytes.length || length > bytes.length - offset) fail()
    return decoder.decode(bytes.subarray(offset, offset + length))
  }
  const string = (index: number) => readString(16 + index * 8)
  let nextID = 0
  const idList = (count: number) =>
    Array.from({ length: count }, () => readString(orderOffset + nextID++ * 8))
  const order = idList(orderCount)
  const [labelledBy, describedBy, controls, activeDescendant, owns, errorMessage] =
    relatedCounts.map(idList)
  const booleans = semantic ? view.getUint32(base + 76, true) : 0
  const booleanState = (key: (typeof BOOLEAN_STATES)[number]) => {
    const state = (booleans >> (2 * BOOLEAN_STATES.indexOf(key))) & 3
    if (state === 3) fail()
    return state === 0 ? undefined : state === 2
  }
  const relevant = semantic ? view.getUint32(base + 108, true) : 0
  const setSize = semantic ? view.getInt32(base + 88, true) : 0
  const htmlLabel = booleans >>> HTML_LABEL_SHIFT
  const labelFor = semantic ? readString(base + 112) : undefined
  if (
    htmlLabel > 4 ||
    relevant > 7 ||
    setSize < -1 ||
    (!semantic && extended && view.getUint32(base + 76, true))
  )
    fail()
  return {
    flags: flags & PROPS_FLAGS,
    role: view.getUint32(4, true),
    semanticRole: semantic ? readString(base + 80) || undefined : undefined,
    htmlLabel: AccessibilityTokens.htmlLabel[htmlLabel] || undefined,
    labelFor: booleans & HAS_LABEL_FOR ? labelFor : undefined,
    container: view.getUint32(8, true),
    label: string(0),
    hint: string(1),
    value: string(2),
    identifier: string(3),
    language: extended ? string(4 + count * 2) : undefined,
    largeContentTitle: extended ? string(5 + count * 2) : undefined,
    nativeID: extended ? string(6 + count * 2) : undefined,
    order,
    range,
    pressed: AccessibilityTokens.pressed[(states >> STATES.pressed) & 3] || undefined,
    current: AccessibilityTokens.current[(states >> STATES.current) & 7] || undefined,
    hasPopup: AccessibilityTokens.hasPopup[(states >> STATES.hasPopup) & 7] || undefined,
    orientation:
      AccessibilityTokens.orientation[(states >> STATES.orientation) & 3] || undefined,
    disabled: booleanState('disabled'),
    selected: booleanState('selected'),
    required: booleanState('required') ?? ((states & REQUIRED) !== 0 || undefined),
    invalid: booleanState('invalid') ?? ((states & INVALID) !== 0 || undefined),
    readOnly: booleanState('readOnly'),
    multiselectable: booleanState('multiselectable'),
    atomic: booleanState('atomic'),
    busy: booleanState('busy'),
    liveOff: (booleans & LIVE_OFF) !== 0 || undefined,
    relevant: relevant || undefined,
    level: level || undefined,
    setSize: setSize || undefined,
    positionInSet: semantic ? view.getUint32(base + 92, true) || undefined : undefined,
    labelledBy,
    describedBy,
    controls,
    activeDescendant,
    owns,
    errorMessage,
    actions: Array.from({ length: count }, (_, index) => ({
      name: string(4 + index * 2),
      label: string(5 + index * 2),
    })),
  }
}

const attributeRoles = [
  '',
  'button',
  'link',
  'img',
  '',
  'heading',
  'searchbox',
  'slider',
  'switch',
  'button',
  'tab',
  'summary',
  'checkbox',
  'radio',
  'button',
  'tablist',
  'progressbar',
]

function attribute(value: string | boolean | number | undefined) {
  return value === undefined || value === '' ? undefined : String(value)
}

// the record as the role, aria-*, lang, id and data-testid attributes an element
// carries on the web; undefined removes one
export function accessibilityAttributes(
  props: AccessibilityProps,
): Record<string, string | undefined> {
  const flags = props.flags ?? 0
  const flag = (mask: number) => (flags & mask ? true : undefined)
  const semanticRole = props.semanticRole
  return {
    role: attribute(
      semanticRole === 'image'
        ? 'img'
        : semanticRole === 'DescriptionList'
          ? 'list'
          : (semanticRole ?? attributeRoles[props.role ?? 0]),
    ),
    'aria-label': attribute(props.label),
    'aria-description': attribute(props.hint),
    'aria-valuetext': attribute(props.value),
    'aria-valuemin': attribute(props.range?.[0]),
    'aria-valuemax': attribute(props.range?.[1]),
    'aria-valuenow': attribute(props.range?.[2]),
    'aria-hidden': attribute(flag(AccessibilityFlag.hidden)),
    'aria-disabled': attribute(props.disabled ?? flag(AccessibilityFlag.disabled)),
    'aria-selected': attribute(props.selected ?? flag(AccessibilityFlag.selected)),
    'aria-checked': attribute(
      flag(AccessibilityFlag.mixed)
        ? 'mixed'
        : (flag(AccessibilityFlag.checked) ??
            (flag(AccessibilityFlag.unchecked) && false)),
    ),
    'aria-expanded': attribute(
      flag(AccessibilityFlag.expanded) ?? (flag(AccessibilityFlag.collapsed) && false),
    ),
    'aria-busy': attribute(props.busy ?? flag(AccessibilityFlag.busy)),
    'aria-modal': attribute(flag(AccessibilityFlag.modal)),
    'aria-live': flag(AccessibilityFlag.liveAssertive)
      ? 'assertive'
      : flag(AccessibilityFlag.livePolite)
        ? 'polite'
        : props.liveOff
          ? 'off'
          : undefined,
    'aria-atomic': attribute(props.atomic),
    'aria-relevant': attribute(
      props.relevant === undefined
        ? undefined
        : ['additions', 'removals', 'text']
            .filter((_, index) => props.relevant! & (1 << index))
            .join(' '),
    ),
    'aria-pressed': attribute(props.pressed),
    'aria-current': attribute(props.current),
    'aria-haspopup': attribute(props.hasPopup),
    'aria-orientation': attribute(props.orientation),
    'aria-required': attribute(props.required),
    'aria-invalid': attribute(props.invalid),
    'aria-readonly': attribute(props.readOnly),
    'aria-multiselectable': attribute(props.multiselectable),
    'aria-level': attribute(props.level),
    'aria-posinset': attribute(props.positionInSet),
    'aria-setsize': attribute(props.setSize),
    'aria-labelledby': attribute(props.labelledBy?.join(' ')),
    'aria-describedby': attribute(props.describedBy?.join(' ')),
    'aria-controls': attribute(props.controls?.join(' ')),
    'aria-activedescendant': attribute(props.activeDescendant?.[0]),
    'aria-owns': attribute(props.owns?.join(' ')),
    'aria-errormessage': attribute(props.errorMessage?.join(' ')),
    lang: attribute(props.language),
    id: attribute(props.nativeID),
    'data-testid': attribute(props.identifier),
  }
}
