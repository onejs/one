import {
  forwardRef,
  use,
  useCallback,
  useContext,
  useImperativeHandle,
  useInsertionEffect,
  useLayoutEffect,
  useRef,
  useState,
  type ForwardRefExoticComponent,
  type RefAttributes,
} from 'react'
import {
  MarkdownEdit,
  type MarkdownTaskEvent,
  type MarkdownUpdate,
} from '../markdown/contract'
import { nativeAccessibility } from '../native/accessibility'
import { nodeEvents } from '../native/event-handlers'
import { nativeRef } from '../native/ref'
import { EventType, GestureState } from '../web/coreContract'
import { Box, CoreContext, PeachInstance } from '../web/react-client'
import { serializeColor } from '../web/rn-inline-style'
import type { ViewProps } from '../../../one-v3/src/style/nativeStyleTypes'

declare global {
  function __peachCall(op: 'markdownImageSource', node: number): string | undefined
}

function releaseMarkdown(node: number) {
  __peachCall('markdownRelease', node)
}

const markdownHosts = new WeakMap<PeachInstance, Set<number>>()

// native inline runs can own links or task gestures. passive glyphs bubble through
// their Markdown box like text drawn directly by its enclosing DOM element.
function markdownTapTarget(
  node: PeachInstance,
  hit: number,
  x: number,
  y: number,
): PeachInstance | undefined {
  const controls = markdownHosts.get(node)
  if (controls) {
    if (controls.has(hit)) return
    const { core, surface } = node.container
    return core.hitTest?.(x, y, surface, node.node) === hit ? node : undefined
  }
  for (const child of node.children) {
    const target = markdownTapTarget(child, hit, x, y)
    if (target) return target
  }
}

type Style = Record<string, unknown>
type Presentation = {
  styles: Props['markdownStyle']
  allowTrailingMargin: Props['allowTrailingMargin']
  allowFontScaling: Props['allowFontScaling']
  fontScalingRamp: Props['fontScalingRamp']
  maxFontSizeMultiplier: Props['maxFontSizeMultiplier']
  selectable: boolean
  taskToggle: boolean
  source: string
  sealedSource: number
  configuration: string | undefined
  end: number
}

type Props = ViewProps & {
  markdown: string
  // html mounts the element tree a browser builds for the markdown inside a
  // `div.one-markdown-text`, styled by stylesheets instead of markdownStyle
  html?: boolean
  markdownStyle?: Record<string, Style>
  allowTrailingMargin?: boolean
  allowFontScaling?: boolean
  fontScalingRamp?: 'oneBody'
  maxFontSizeMultiplier?: number
  selectable?: boolean
  virtualization?: { estimate: number; lead?: number; followEnd?: boolean }
  onLinkPress?(event: { nativeEvent: { url: string } }): void
  onImagePress?(event: {
    nativeEvent: { url: string; altText: string }
    zoomSource(): string | undefined
  }): void
  enableImagePress?: boolean
  enableTaskListItemToggle?: boolean
  streamingAnimation?: boolean
  onTaskListItemPress?(event: { nativeEvent: MarkdownTaskEvent }): void
}

const properties = new Set([
  'markdown',
  'html',
  'markdownStyle',
  'allowTrailingMargin',
  'onLinkPress',
  'onImagePress',
  'enableImagePress',
  'onTextPress',
  'onLinkContextMenuItemPress',
  'onTaskListItemPress',
  'streamingAnimation',
  'onCopyPress',
  'onLatexError',
  'onCodeBlockPress',
  'onContextMenuItemPress',
  'onSelectionCopy',
  'selectable',
  'isGFM',
  'enableTaskListItemToggle',
  'enableLinkPreview',
  'enableBlockContextMenu',
  'allowFontScaling',
  'fontScalingRamp',
  'maxFontSizeMultiplier',
  'virtualization',
  'style',
  'onLayout',
  'accessible',
  'accessibilityLabel',
  'accessibilityHint',
  'accessibilityRole',
  'accessibilityState',
  'accessibilityValue',
  'accessibilityElementsHidden',
  'accessibilityViewIsModal',
  'shouldGroupAccessibilityChildren',
  'importantForAccessibility',
  'testID',
])

const inactiveDefaults: Record<string, unknown> = {
  enableTextPress: false,
  enableCodeBlockPress: false,
  enableCodeBlockWrapToggle: true,
  imageSources: [],
  linkContextMenuItems: [],
  linkRecognition: {
    text: {
      pattern: '',
      caseInsensitive: false,
      dotAll: false,
      isDisabled: true,
      isDefault: false,
    },
    inlineCode: {
      pattern: '',
      caseInsensitive: false,
      dotAll: false,
      isDisabled: true,
      isDefault: false,
    },
  },
  numberOfLines: 0,
  writingDirection: 'first-strong',
  spoilerOverlay: 'particles',
  contextMenuItems: [],
  imageRequestHeaders: [],
  streamingConfig: {
    tableMode: 'progressive',
    codeBlockMode: 'progressive',
    mediaMode: 'progressive',
  },
  md4cFlags: {
    underline: false,
    superscript: false,
    subscript: false,
    strikethrough: false,
    latexMath: true,
    highlight: false,
    hardSoftBreaks: false,
    preserveBlankLines: false,
    admonitions: true,
  },
  selectionMenuConfig: {
    copyAsMarkdown: true,
    copyImageUrl: true,
    copyLabel: 'Copy',
    copyAsMarkdownLabel: 'Copy as Markdown',
    copyImageUrlLabel: 'Copy Image URL',
    copyImageUrlsLabel: 'Copy {count} Image URLs',
    copyImageUrlPluralTemplates: [],
  },
  accessibilityLabels: {
    list: {
      bulletPoint: 'Bullet point',
      nestedBulletPoint: 'Nested bullet point',
      orderedItem: 'List item {n}',
      nestedOrderedItem: 'Nested list item {n}',
    },
    blockquote: { quote: 'Blockquote', nestedQuote: 'Nested blockquote' },
    table: { row: 'Row {n}: {content}' },
    math: { equation: new Set(['Math: {speech}', 'Math: {latex}']) },
    codeBlock: { wrap: 'Wrap lines', unwrap: 'Disable line wrap' },
    rotor: { headings: 'Headings', links: 'Links', images: 'Images' },
  },
}

function inactive(value: unknown, expected: unknown): boolean {
  if (expected === true) return value === true || value === false
  if (Array.isArray(expected)) return Array.isArray(value) && value.length === 0
  if (expected instanceof Set) return expected.has(value)
  if (typeof expected !== 'object' || expected === null) return value === expected
  return (
    typeof value === 'object' &&
    value !== null &&
    !Array.isArray(value) &&
    Object.entries(value).every(
      ([key, item]) =>
        Object.hasOwn(expected, key) && inactive(item, Reflect.get(expected, key)),
    )
  )
}

function packedColor(value: unknown) {
  if (typeof value !== 'number')
    throw new Error('markdown requires normalized native colors')
  return value >>> 0
}

function markdownColor(value: unknown, key = 'color') {
  if (value != null)
    return typeof value === 'number' ? value >>> 0 : serializeColor(value, key)
}

const backgroundColor = (value: unknown) => markdownColor(value, 'backgroundColor')

const markdownText = (style: Style) => [
  style.fontSize,
  style.fontFamily,
  style.fontWeight,
  style.fontStyle,
  style.lineHeight,
  markdownColor(style.color),
  style.marginTop,
  style.marginBottom,
  style.marginLeft,
  style.textAlign,
]
const verticalLengths = [
  'fontSize',
  'lineHeight',
  'height',
  'marginTop',
  'marginBottom',
  'padding',
  'borderWidth',
  'cellPaddingVertical',
  'headerCellPaddingVertical',
  'itemSpacing',
]

const syntaxTokens = [
  'plain',
  'keyword',
  'string',
  'number',
  'comment',
  'function',
  'type',
  'property',
  'tag',
  'attribute',
  'operator',
  'punctuation',
  'inserted',
  'deleted',
]

function compileMarkdownAppearance(styles: Record<string, Style>) {
  const naturalHeight = Object.values(styles).every((style) =>
    verticalLengths.every((key) => {
      const value = style[key]
      return typeof value === 'number'
        ? Number.isFinite(value) && value >= 0
        : value == null || value === ''
    }),
  )
  const { paragraph, blockquote, code, codeBlock, table, image, thematicBreak } = styles
  const { gapWidth, itemSpacing } = styles.list!
  const link = styles.link!
  const colors = codeBlock!.syntaxColors
  const formats = [
    { text: styles.strong && markdownText(styles.strong) },
    { text: styles.em && markdownText(styles.em) },
    {
      color: { color: markdownColor(styles.strikethrough!.color) },
      declarations: { 'text-decoration-line': 'line-through' },
    },
    {
      text: markdownText(code!),
      declarations: {
        'background-color': backgroundColor(code!.backgroundColor),
        'border-radius': code!.borderRadius,
        'padding-horizontal': code!.paddingHorizontal,
      },
    },
    {
      color: { color: markdownColor(link.color) },
      declarations: {
        'text-decoration-line': link.underline ? 'underline' : 'none',
      },
    },
  ]
  const syntax =
    colors && typeof colors === 'object'
      ? syntaxTokens.map((token) => {
          const color: unknown = Reflect.get(colors, token)
          return color === undefined ? undefined : { color: markdownColor(color) }
        })
      : undefined
  const { aspectRatio, maxHeight, height, borderRadius, resizeMode } = image!
  const blockSources = Object.fromEntries(
    [
      'paragraph',
      'h1',
      'h2',
      'h3',
      'h4',
      'h5',
      'h6',
      'blockquote',
      'list',
      'codeBlock',
      'table',
      'image',
      'thematicBreak',
    ].map((name) => {
      const source = styles[name]!
      return [
        name,
        {
          text:
            name === 'image' || name === 'thematicBreak'
              ? undefined
              : markdownText(source),
          marginTop: Number(source.marginTop ?? 0),
          marginBottom: Number(source.marginBottom ?? 0),
        },
      ]
    }),
  )
  const appearance = {
    inset: styles.inset,
    paragraphColor: { color: markdownColor(paragraph!.color) },
    blockSources,
    blockOptions: {
      list: { 'row-gap': itemSpacing },
      quote: {
        'border-left-color': markdownColor(blockquote!.borderColor, 'borderLeftColor'),
        'border-left-width': blockquote!.borderWidth,
        'padding-left': blockquote!.gapWidth,
        'background-color': backgroundColor(blockquote!.backgroundColor),
        'row-gap': paragraph?.marginBottom ?? blockquote!.marginBottom,
      },
      code: {
        'background-color': backgroundColor(codeBlock!.backgroundColor),
        'border-width': codeBlock!.borderWidth,
        'border-color': markdownColor(codeBlock!.borderColor, 'borderColor'),
        'border-radius': codeBlock!.borderRadius,
      },
      rule: {
        height: thematicBreak!.height,
        'background-color': backgroundColor(thematicBreak!.color),
        'margin-top': thematicBreak!.marginTop,
        'margin-bottom': thematicBreak!.marginBottom,
      },
      table: {
        'border-width': table!.borderWidth,
        'border-color': markdownColor(table!.borderColor, 'borderColor'),
        'border-radius': table!.borderRadius,
      },
      cellPadding: { 'padding-horizontal': table!.cellPaddingHorizontal },
      cellBody: {
        color: markdownColor(table!.color),
        'padding-vertical': table!.cellPaddingVertical,
      },
      cellPaddingWidth: Number(table!.cellPaddingHorizontal),
      header: {
        color: markdownColor(table!.headerTextColor),
        'font-family': table!.headerFontFamily || undefined,
        'background-color': backgroundColor(table!.headerBackgroundColor),
        'padding-vertical':
          table!.headerCellPaddingVertical ?? table!.cellPaddingVertical,
      },
      odd: {
        'background-color': backgroundColor(table!.rowOddBackgroundColor),
      },
      even: {
        'background-color': backgroundColor(table!.rowEvenBackgroundColor),
      },
      image: { 'margin-top': image!.marginTop, 'margin-bottom': image!.marginBottom },
    },
    markerWidth: Math.max(12, 8 + (typeof gapWidth === 'number' ? gapWidth : 9)),
    codeContent: { padding: codeBlock!.padding },
    formats,
    syntax,
    images: {
      inlineSize: styles.inlineImage!.size,
      aspectRatio: Number(aspectRatio) || undefined,
      maxHeight,
      height,
      borderRadius,
      resizeMode,
    },
  }
  const configuration = {
    fontSize: styles.paragraph!.fontSize,
    codeFontSize: codeBlock!.fontSize,
    foreground: packedColor(styles.paragraph!.color),
    link: packedColor(styles.link!.color),
    codeBackground: packedColor(codeBlock!.backgroundColor),
    codeFontFamily: codeBlock!.fontFamily,
    naturalHeight,
  }
  return { appearance, configuration, key: JSON.stringify(configuration) }
}

type CompiledAppearance = {
  appearance: Record<string, unknown>
  configuration: Record<string, unknown>
  key: string
  serialized?: Map<string, string>
}

function serializeMarkdownConfig(
  compiled: CompiledAppearance,
  configuration: Record<string, unknown>,
  allowFontScaling: boolean,
  fontScalingRamp: Props['fontScalingRamp'],
  maxFontSizeMultiplier: Props['maxFontSizeMultiplier'],
  allowTrailingMargin: Props['allowTrailingMargin'],
  selectable: boolean,
  virtualized: boolean,
): string {
  if (!virtualized) {
    const variantKey = `${allowFontScaling}|${fontScalingRamp ?? ''}|${maxFontSizeMultiplier ?? ''}|${allowTrailingMargin ?? ''}|${selectable}`
    const cached = compiled.serialized?.get(variantKey)
    if (cached !== undefined) return cached
    const json = JSON.stringify({
      ...configuration,
      appearance: {
        ...compiled.appearance,
        fontScaling: [allowFontScaling, fontScalingRamp, maxFontSizeMultiplier],
        allowTrailingMargin,
        selectable,
      },
    })
    let cache = compiled.serialized
    if (!cache) {
      cache = new Map()
      compiled.serialized = cache
    }
    if (cache.size < 16) cache.set(variantKey, json)
    return json
  }
  return JSON.stringify({
    ...configuration,
    appearance: {
      ...compiled.appearance,
      fontScaling: [allowFontScaling, fontScalingRamp, maxFontSizeMultiplier],
      allowTrailingMargin,
      selectable,
    },
  })
}

const compiledAppearances = new WeakMap<Record<string, Style>, CompiledAppearance>()
const htmlAppearance: CompiledAppearance = {
  appearance: { html: true },
  configuration: { html: true },
  key: 'html',
}

function compiledAppearance(styles: Props['markdownStyle']): CompiledAppearance {
  if (!styles) return htmlAppearance
  const cached = compiledAppearances.get(styles)
  if (cached) return cached
  const compiled = compileMarkdownAppearance(styles)
  compiledAppearances.set(styles, compiled)
  return compiled
}

export const NativeMarkdown: ForwardRefExoticComponent<Props & RefAttributes<unknown>> =
  forwardRef<unknown, Props>(function NativeMarkdown(props, forwarded) {
    for (const [name, value] of Object.entries(props))
      if (
        value != null &&
        !properties.has(name) &&
        !(
          Object.hasOwn(inactiveDefaults, name) && inactive(value, inactiveDefaults[name])
        )
      )
        throw new Error(`unsupported native Markdown prop ${name}`)
    const { markdownStyle: styles, onLayout } = props
    const ref = useRef<PeachInstance>(null)
    // an html document's host is the div an intrinsic element mounts as
    const attachElement = useCallback((element: unknown) => {
      ref.current = element instanceof PeachInstance ? element : null
    }, [])
    const latest = useRef(props),
      core = useContext(CoreContext)
    if (core?.prepareMarkdown) use(core.prepareMarkdown())
    const presentation = useRef<Presentation>(null)
    const [controls] = useState(() => new Set<number>())
    const subscriptions = useRef(new Map<number, (() => void)[]>())
    const rangeListener = useRef<{ root: string; dispose: () => void }>(null)
    const [window, setWindow] = useState({ first: 0, end: 0 })
    if (!props.html === !styles)
      throw new Error('native Markdown takes either html or markdownStyle')
    const compiled = compiledAppearance(props.html ? undefined : styles)
    useLayoutEffect(() => {
      latest.current = props
    }, [props])
    useImperativeHandle(forwarded, () => nativeRef(ref.current!))
    const update = useCallback(() => {
      const parent = ref.current!.node
      const previous = presentation.current
      const taskToggle = props.enableTaskListItemToggle !== false
      const selectable = props.selectable !== false
      const full =
        !previous ||
        previous.styles !== styles ||
        previous.allowTrailingMargin !== props.allowTrailingMargin ||
        previous.allowFontScaling !== props.allowFontScaling ||
        previous.fontScalingRamp !== props.fontScalingRamp ||
        previous.maxFontSizeMultiplier !== props.maxFontSizeMultiplier ||
        previous.selectable !== selectable ||
        previous.taskToggle !== taskToggle
      const virtualization = props.virtualization
      const configuration = virtualization
        ? {
            ...compiled.configuration,
            estimate: virtualization.estimate,
            lead: virtualization.lead ?? 2,
            followEnd: virtualization.followEnd ?? false,
          }
        : compiled.configuration
      const configurationKey = virtualization
        ? JSON.stringify(configuration)
        : compiled.key
      const source = props.markdown.includes('\r')
        ? props.markdown.replace(/\r\n?/g, '\n')
        : props.markdown
      let edit = MarkdownEdit.reset
      let start = 0
      if (previous?.configuration === configurationKey) {
        const split = previous.source.length
        const before = source.charCodeAt(split - 1)
        const after = source.charCodeAt(split)
        const splitsSurrogatePair =
          before >= 0xd800 && before <= 0xdbff && after >= 0xdc00 && after <= 0xdfff
        if (!splitsSurrogatePair && source.startsWith(previous.source)) {
          edit = MarkdownEdit.append
          start = split
        } else if (source.startsWith(previous.source.slice(0, previous.sealedSource))) {
          edit = MarkdownEdit.replaceOpen
          start = previous.sealedSource
        }
      }
      // a failed native update can already have committed the text delta.
      if (previous) previous.configuration = undefined
      function present({ root, end, sealedSource, blocks }: MarkdownUpdate) {
        const listener = rangeListener.current
        if (listener && (!props.virtualization || listener.root !== root)) {
          listener.dispose()
          rangeListener.current = null
        }
        if (props.virtualization && !rangeListener.current) {
          rangeListener.current = {
            root,
            dispose: nodeEvents.subscribe(Number(root), EventType.listRange, (event) => {
              if (event.type === EventType.listRange)
                setWindow({ first: event.first, end: event.end })
            }),
          }
        }
        const clear = (index: number) => {
          const dispose = subscriptions.current.get(index)
          if (dispose) {
            for (const unsubscribe of dispose) unsubscribe()
            subscriptions.current.delete(index)
          }
        }
        const oldEnd = previous?.end ?? 0
        for (let index = end; index < oldEnd; index++) clear(index)
        function subscribeControl(...args: Parameters<typeof nodeEvents.subscribe>) {
          const node = args[0]
          controls.add(node)
          const unsubscribe = nodeEvents.subscribe(...args)
          return () => {
            controls.delete(node)
            unsubscribe()
          }
        }
        for (const block of blocks) {
          const { index } = block
          clear(index)
          if (block.node === '0') continue
          const dispose: (() => void)[] = []
          const task = block.task
          if (task)
            dispose.push(
              subscribeControl(Number(task.node), EventType.gesture, (event) => {
                if (
                  event.type !== EventType.gesture ||
                  event.recognizer.toString() !== task.tap ||
                  event.state !== GestureState.ended ||
                  latest.current.enableTaskListItemToggle === false
                )
                  return
                const nativeEvent = __peachCall('markdownTask', parent, index)
                latest.current.onTaskListItemPress?.({ nativeEvent })
              }),
            )
          for (const run of block.runs) {
            if (run.image) {
              const node = Number(run.node)
              const { target, tap } = run
              if (target && tap)
                dispose.push(
                  subscribeControl(node, EventType.gesture, (event) => {
                    if (
                      event.type === EventType.gesture &&
                      event.recognizer.toString() === tap &&
                      event.state === GestureState.ended &&
                      latest.current.enableImagePress !== false
                    )
                      latest.current.onImagePress?.({
                        nativeEvent: { url: target, altText: run.alt ?? '' },
                        zoomSource: () => __peachCall('markdownImageSource', node),
                      })
                  }),
                )
              continue
            }
            const kind = run.tap === '0' ? EventType.textLink : EventType.gesture
            dispose.push(
              subscribeControl(Number(run.node), kind, (event) => {
                if (
                  event.type === kind &&
                  (event.type === EventType.textLink ||
                    (event.recognizer.toString() === run.tap &&
                      event.state === GestureState.ended))
                )
                  latest.current.onLinkPress?.({ nativeEvent: { url: run.target } })
              }),
            )
          }
          if (dispose.length) subscriptions.current.set(index, dispose)
        }
        presentation.current = {
          styles,
          allowTrailingMargin: props.allowTrailingMargin,
          allowFontScaling: props.allowFontScaling,
          fontScalingRamp: props.fontScalingRamp,
          maxFontSizeMultiplier: props.maxFontSizeMultiplier,
          selectable,
          taskToggle,
          source,
          sealedSource,
          configuration: configurationKey,
          end,
        }
      }
      const serializedConfig =
        full || edit === MarkdownEdit.reset
          ? serializeMarkdownConfig(
              compiled,
              configuration,
              props.allowFontScaling ?? true,
              props.fontScalingRamp,
              props.maxFontSizeMultiplier,
              props.allowTrailingMargin,
              selectable,
              Boolean(virtualization),
            )
          : ''
      const appendedSeal = __peachCall(
        'markdown',
        parent,
        source.slice(start).toWellFormed(),
        serializedConfig,
        edit,
        Number(props.streamingAnimation === true),
        Number(full || edit === MarkdownEdit.reset),
        Number(taskToggle),
        props.virtualization ? window.first : -1,
        window.end,
        present,
      )
      if (appendedSeal !== undefined && previous) {
        previous.source = source
        previous.sealedSource = appendedSeal
        previous.configuration = configurationKey
      }
    }, [
      props.markdown,
      styles,
      props.allowTrailingMargin,
      props.allowFontScaling,
      props.fontScalingRamp,
      props.maxFontSizeMultiplier,
      props.selectable,
      props.enableTaskListItemToggle,
      compiled,
      props.streamingAnimation,
      props.virtualization,
      props.html,
      window,
      core,
      controls,
    ])
    // a paused activity disconnects layout effects but keeps the native host.
    const mounted = useRef<{ update: () => void; dispose: () => void } | null>(null)
    const html = !!props.html
    useInsertionEffect(
      () => () => {
        mounted.current?.dispose()
        mounted.current = null
      },
      [html],
    )
    useLayoutEffect(() => {
      if (mounted.current?.update === update) return
      update()
      if (mounted.current) {
        mounted.current.update = update
        return
      }
      const host = ref.current!
      const node = host.node
      const content = { release: releaseMarkdown, deferred: false }
      host.nativeContent = content
      markdownHosts.set(host, controls)
      host.container.nativeTapTarget = markdownTapTarget
      mounted.current = {
        update,
        dispose() {
          markdownHosts.delete(host)
          rangeListener.current?.dispose()
          rangeListener.current = null
          for (const dispose of subscriptions.current.values())
            for (const unsubscribe of dispose) unsubscribe()
          subscriptions.current.clear()
          presentation.current = null
          host.nativeContent = undefined
          if (!content.deferred) content.release(node)
        },
      }
    }, [update])
    if (html) return <div ref={attachElement} className="one-markdown-text" />
    return (
      <Box
        ref={ref}
        rnStyle={props.style}
        accessibility={nativeAccessibility(props)}
        onFrame={
          onLayout && (({ frame }) => onLayout({ nativeEvent: { layout: frame } }))
        }
      />
    )
  })
