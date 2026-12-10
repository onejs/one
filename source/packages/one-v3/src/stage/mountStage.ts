import { PointerPhase } from '../platform/gesture/gestureContract'
import { playSkinSound } from '../skin/skinSoundPlayer'
import { hostStageAudio } from './audioHost'
import { createTextMirror, type StageTextMirror } from './textMirror'
import type {
  FromStage,
  StageAccessible,
  StageSize,
  StageTextEvent,
  ToStage,
} from './protocol'
import type { StageFit, StageHandle, StageProps } from './stageTypes'

// a stage on a page: a canvas the stage worker draws into, sized by `fit`, and
// the page input it receives forwarded in stage points.
//   contain: the app lays out at width by height and scales to fit, drawn at
//            the display's density
//   pixel:   whole-number scaling with nearest-neighbor pixels, for pixel art
//   fill:    the app lays out at the element's own size

type Layout = { css: { width: number; height: number }; size: StageSize }

function layout(
  fit: StageFit,
  width: number,
  height: number,
  box: DOMRectReadOnly,
  density: number,
): Layout {
  if (fit === 'fill')
    return {
      css: { width: box.width, height: box.height },
      size: { width: box.width, height: box.height, scale: density },
    }
  const ratio = Math.min(box.width / width, box.height / height)
  if (fit === 'pixel') {
    // whole device pixels per stage pixel
    const factor = Math.max(1, Math.floor(ratio * density))
    return {
      css: { width: (width * factor) / density, height: (height * factor) / density },
      size: { width, height, scale: 1 },
    }
  }
  const scale = Math.max(ratio, 0.1)
  return {
    css: { width: width * scale, height: height * scale },
    size: { width, height, scale: scale * density },
  }
}

// the stage's accessibility tree as transparent elements over the canvas, so
// screen readers read and activate what the canvas draws. text fields also
// take native editing input.
type Mirror = {
  root: HTMLDivElement
  elements: Map<number, HTMLElement>
  nodes: WeakMap<Element, StageAccessible>
  editors: WeakMap<Element, StageTextMirror>
}

function mirrorTree(
  mirror: Mirror,
  tree: readonly StageAccessible[],
  scale: number,
  sendText: (node: number, event: StageTextEvent) => number,
  revision?: number,
) {
  const next = new Map<number, HTMLElement>()
  const placed = new Map<Element, Element>()
  const rects = new Map(tree.map((item) => [item.node, item.rect]))
  for (const item of tree) {
    const previous = mirror.elements.get(item.node)
    const tag = item.editor?.tag ?? 'div'
    let element = previous
    if (element?.localName !== tag) {
      previous?.remove()
      if (item.editor) {
        const editor = createTextMirror(item.editor.tag, (event) =>
          sendText(item.node, event),
        )
        element = editor.element
        mirror.editors.set(element, editor)
      } else element = document.createElement('div')
    }
    for (const name of element.getAttributeNames())
      if (name !== 'style' && name !== 'tabindex' && !(name in item.attributes))
        element.removeAttribute(name)
    for (const [name, value] of Object.entries(item.attributes))
      if (element.getAttribute(name) !== value) element.setAttribute(name, value)
    const origin = (item.parent !== undefined && rects.get(item.parent)) || { x: 0, y: 0 }
    Object.assign(element.style, {
      position: 'absolute',
      overflow: 'hidden',
      whiteSpace: 'nowrap',
      // the core draws the focus ring into the canvas
      outline: 'none',
      left: `${(item.rect.x - origin.x) * scale}px`,
      top: `${(item.rect.y - origin.y) * scale}px`,
      width: `${item.rect.width * scale}px`,
      height: `${item.rect.height * scale}px`,
    })
    const text = item.text ?? ''
    if (item.editor) {
      if (revision !== undefined)
        mirror.editors.get(element)?.sync(item.editor.state, revision)
    } else if (element.firstChild?.nodeType === Node.TEXT_NODE)
      element.firstChild.textContent = text
    else element.prepend(text)
    // moving a focused element would blur it, so only misplaced ones move
    const parent = (item.parent !== undefined && next.get(item.parent)) || mirror.root
    const after = placed.get(parent)
    const before = after
      ? after.nextSibling
      : parent === mirror.root
        ? parent.firstChild
        : (parent.firstChild?.nextSibling ?? null)
    if (element !== before) parent.insertBefore(element, before)
    placed.set(parent, element)
    mirror.nodes.set(element, item)
    next.set(item.node, element)
  }
  for (const [node, element] of mirror.elements) if (!next.has(node)) element.remove()
  mirror.elements = next
}

const pointerPhases = {
  pointerdown: PointerPhase.down,
  pointermove: PointerPhase.move,
  pointerup: PointerPhase.up,
  pointercancel: PointerPhase.cancel,
} satisfies Record<string, PointerPhase>

export type MountedStage = StageHandle & {
  setLabel(label?: string): void
  dispose(): void
}

export function mountStage(
  box: HTMLDivElement,
  {
    worker,
    width,
    height,
    fit = 'contain',
    onError: reportError = console.error,
  }: Pick<StageProps, 'worker' | 'width' | 'height' | 'fit' | 'onError'>,
): MountedStage | undefined {
  const activeElement = () => {
    const root = box.getRootNode()
    return root instanceof Document || root instanceof ShadowRoot
      ? root.activeElement
      : null
  }
  // a transferred canvas belongs to one worker for the lifetime of this effect
  const canvas = document.createElement('canvas')
  canvas.tabIndex = 0
  canvas.setAttribute('role', 'application')
  canvas.style.touchAction = 'none'
  canvas.style.outline = 'none'
  if (fit === 'pixel') canvas.style.imageRendering = 'pixelated'
  canvas.style.gridArea = '1 / 1'
  const mirror: Mirror = {
    root: document.createElement('div'),
    elements: new Map(),
    nodes: new WeakMap(),
    editors: new WeakMap(),
  }
  // browser metrics of transparent stand-ins, not the painted layout; one verify skips it
  // and waits for it to leave '' (loading) for 'ready' or 'failed'
  mirror.root.dataset.oneStageMirror = ''
  Object.assign(mirror.root.style, {
    gridArea: '1 / 1',
    position: 'relative',
    overflow: 'clip',
    pointerEvents: 'none',
    color: 'transparent',
  })
  let tree: readonly StageAccessible[] = []
  box.append(canvas, mirror.root)
  let thread: Worker
  try {
    thread =
      typeof worker === 'function' ? worker() : new Worker(worker, { type: 'module' })
  } catch (error) {
    reportError(error instanceof Error ? error.message : String(error))
    canvas.remove()
    mirror.root.remove()
    return
  }
  const listeners = new AbortController()
  const { signal } = listeners
  const hitTests = new Map<number, (hit: boolean) => void>()
  let hitTestId = 0
  const stop = () => {
    if (signal.aborted) return
    listeners.abort()
    observer.disconnect()
    resolution.removeEventListener('change', densityChanged)
    audio.close()
    for (const resolve of hitTests.values()) resolve(false)
    hitTests.clear()
    thread.terminate()
  }
  let ready = false
  const fail = (message: string) => {
    mirror.root.dataset.oneStageMirror = 'failed'
    if (!ready) stop()
    reportError(message)
  }
  const post = (message: ToStage, transfer: Transferable[] = []) =>
    thread.postMessage(message, transfer)
  mirror.root.addEventListener(
    'one-stage-hit-test',
    (event) => {
      if (!(event instanceof CustomEvent) || !(event.target instanceof Element)) return
      const node = mirror.nodes.get(event.target)
      if (!node || !current) return
      const rect = canvas.getBoundingClientRect()
      const id = ++hitTestId
      event.detail.result = new Promise<boolean>((resolve) => {
        const timeout = setTimeout(() => {
          hitTests.delete(id)
          resolve(false)
        }, 5000)
        hitTests.set(id, (hit) => {
          clearTimeout(timeout)
          resolve(hit)
        })
      })
      post({
        type: 'hit-test',
        id,
        node: node.node,
        x: ((event.detail.x - rect.left) / rect.width) * current.size.width,
        y: ((event.detail.y - rect.top) / rect.height) * current.size.height,
      })
    },
    { signal },
  )
  let textRevision = 0
  let focusRevision = 0
  let syncingFocus = false
  const sendText = (node: number, event: StageTextEvent) => {
    const revision = textRevision + 1
    textRevision = revision
    if (event.type === 'text-focus') focusRevision = revision
    post({ ...event, node, revision })
    return revision
  }
  const editorTarget = (target: EventTarget | null) =>
    target instanceof Element && mirror.editors.has(target) ? target : null
  const audio = hostStageAudio(post)
  // the page owns the user activation the worker's click came from, so the
  // page opens the picker for it
  const pickFiles = ({
    id,
    accept,
    multiple,
  }: Extract<FromStage, { type: 'pick-files' }>) => {
    const input = document.createElement('input')
    input.type = 'file'
    input.accept = accept.join(',')
    input.multiple = multiple
    const reply = (files: File[] | null) => post({ type: 'picked-files', id, files })
    input.addEventListener('change', () => reply([...(input.files ?? [])]), {
      once: true,
      signal,
    })
    input.addEventListener('cancel', () => reply(null), { once: true, signal })
    try {
      input.showPicker()
    } catch {
      // the activation expired before the worker asked
      reply(null)
    }
  }
  thread.addEventListener(
    'message',
    (event: MessageEvent<FromStage>) => {
      const message = event.data
      if (message.type === 'ready') {
        ready = true
        mirror.root.dataset.oneStageMirror = 'ready'
      } else if (message.type === 'error') fail(message.message)
      else if (message.type === 'hit-test') {
        hitTests.get(message.id)?.(message.hit)
        hitTests.delete(message.id)
      } else if (message.type === 'audio') audio.receive(message)
      else if (message.type === 'accessibility') {
        tree = message.nodes
        mirrorTree(mirror, tree, shownScale(), sendText, message.revision)
      } else if (message.type === 'text-state') {
        const element = mirror.elements.get(message.node)
        if (element) mirror.editors.get(element)?.sync(message.state, message.revision)
      } else if (
        message.type === 'focus' &&
        message.revision >= focusRevision &&
        box.contains(activeElement())
      ) {
        const target =
          (message.node !== null && mirror.elements.get(message.node)) || canvas
        if (target !== activeElement()) {
          target.tabIndex = target === canvas ? 0 : -1
          syncingFocus = true
          target.focus({ preventScroll: true })
          syncingFocus = false
        }
      } else if (message.type === 'skin-sound') playSkinSound(message.sound)
      else if (message.type === 'pick-files') pickFiles(message)
    },
    { signal },
  )
  thread.addEventListener(
    'error',
    (event) => {
      event.preventDefault()
      fail(event.message || 'Stage worker failed to load')
    },
    { signal },
  )
  // the stage starts at the frame's first observed size
  let current: Layout | null = null
  const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)')
  reducedMotion.addEventListener(
    'change',
    (event) => {
      if (current) post({ type: 'reduced-motion', enabled: event.matches })
    },
    { signal },
  )
  const shownScale = () => (current ? current.css.width / current.size.width : 1)
  let bounds: DOMRectReadOnly | undefined
  const resize = () => {
    if (!bounds?.width || !bounds.height) return
    const first = !current
    current = layout(fit, width, height, bounds, window.devicePixelRatio)
    canvas.style.width = `${current.css.width}px`
    canvas.style.height = `${current.css.height}px`
    mirror.root.style.width = canvas.style.width
    mirror.root.style.height = canvas.style.height
    mirrorTree(mirror, tree, shownScale(), sendText)
    if (first) {
      try {
        const offscreen = canvas.transferControlToOffscreen()
        post(
          {
            type: 'start',
            canvas: offscreen,
            supportsAudioSampling: typeof AudioContext !== 'undefined',
            reducedMotion: reducedMotion.matches,
            ...current.size,
          },
          [offscreen],
        )
      } catch (error) {
        fail(error instanceof Error ? error.message : String(error))
      }
    } else post({ type: 'resize', ...current.size })
  }
  const observer = new ResizeObserver(([entry]) => {
    if (!entry) return
    bounds = entry.contentRect
    resize()
  })
  let resolution: MediaQueryList
  const watchResolution = () => {
    resolution = window.matchMedia(`(resolution: ${window.devicePixelRatio}dppx)`)
    resolution.addEventListener('change', densityChanged, { once: true })
  }
  const densityChanged = () => {
    watchResolution()
    resize()
  }
  watchResolution()
  observer.observe(box)

  const at = (event: MouseEvent) => {
    const size = current?.size ?? { width, height }
    const shown = current?.css ?? size
    const editor = editorTarget(event.target)
    const rect = editor && mirror.nodes.get(editor)?.rect
    return {
      x: (rect ? rect.x : 0) + (event.offsetX / shown.width) * size.width,
      y: (rect ? rect.y : 0) + (event.offsetY / shown.height) * size.height,
    }
  }
  const pressed = new Set<number>()
  const point = (event: PointerEvent) => ({
    pointer: event.pointerId,
    ...at(event),
    time: event.timeStamp,
  })
  const listen = (type: keyof typeof pointerPhases) => {
    const phase = pointerPhases[type]
    box.addEventListener(
      type,
      (event) => {
        if (event.target !== canvas && !editorTarget(event.target)) return
        if (phase === PointerPhase.down) {
          if (event.target === canvas) {
            canvas.setPointerCapture(event.pointerId)
            canvas.focus()
          }
          pressed.add(event.pointerId)
        } else if (phase !== PointerPhase.move) pressed.delete(event.pointerId)
        if (
          phase === PointerPhase.move &&
          event.pointerType !== 'touch' &&
          !pressed.has(event.pointerId)
        )
          post({ type: 'hover', exit: false, ...point(event) })
        else post({ type: 'pointer', phase, ...point(event) })
      },
      { signal },
    )
  }
  const leave = (event: PointerEvent) => {
    const editor = editorTarget(event.target)
    if (
      (event.target !== canvas && !editor) ||
      event.relatedTarget === canvas ||
      editorTarget(event.relatedTarget)
    )
      return
    if (editor && pressed.delete(event.pointerId))
      post({ type: 'pointer', phase: PointerPhase.cancel, ...point(event) })
    if (!pressed.has(event.pointerId) && event.pointerType !== 'touch')
      post({ type: 'hover', exit: true, ...point(event) })
  }
  const wheel = (event: WheelEvent) => {
    if (event.target !== canvas && !editorTarget(event.target)) return
    event.preventDefault()
    post({
      type: 'wheel',
      ...at(event),
      dx: event.deltaX,
      dy: event.deltaY,
      time: event.timeStamp,
    })
  }
  const key = (event: KeyboardEvent) => {
    const editor = editorTarget(event.target)
    if (
      (!event.isComposing &&
        (event.key === 'Tab' ||
          (editor instanceof HTMLInputElement && event.key === 'Enter'))) ||
      (!editor && (event.key.length === 1 || event.key.startsWith('Arrow')))
    )
      event.preventDefault()
    post({
      type: 'key',
      hostText: editor !== null,
      key: {
        type: event.type === 'keyup' ? 'keyup' : 'keydown',
        key: event.key,
        code: event.code,
        shiftKey: event.shiftKey,
        ctrlKey: event.ctrlKey,
        altKey: event.altKey,
        metaKey: event.metaKey,
        repeat: event.repeat,
        isComposing: event.isComposing,
      },
    })
  }
  listen('pointerdown')
  listen('pointermove')
  listen('pointerup')
  listen('pointercancel')
  box.addEventListener('pointerout', leave, { signal })
  box.addEventListener('wheel', wheel, { passive: false, signal })
  // keys reach the stage from the canvas and from the mirror element a screen
  // reader focused
  box.addEventListener('keydown', key, { signal })
  box.addEventListener('keyup', key, { signal })
  for (const type of ['focusin', 'focusout'] as const)
    box.addEventListener(
      type,
      (event) => {
        const element = editorTarget(event.target)
        const item = element && mirror.nodes.get(element)
        const focused = type === 'focusin'
        if (
          !syncingFocus &&
          item &&
          (focused ||
            !(event.relatedTarget instanceof Node && box.contains(event.relatedTarget)))
        )
          sendText(item.node, { type: 'text-focus', focused })
      },
      { signal },
    )
  mirror.root.addEventListener(
    'click',
    (event) => {
      if (event.detail && editorTarget(event.target)) return
      // a click on nested text activates the control around it
      for (
        let at = event.target instanceof Element ? event.target : null;
        at && at !== mirror.root;
        at = at.parentElement
      ) {
        const item = mirror.nodes.get(at)
        if (item?.activate) return post({ type: 'activate', node: item.node })
      }
    },
    { signal },
  )
  return {
    post(data, transfer = []) {
      if (!signal.aborted) post({ type: 'app', data }, transfer)
    },
    setLabel(label) {
      if (label === undefined) canvas.removeAttribute('aria-label')
      else canvas.setAttribute('aria-label', label)
    },
    dispose() {
      stop()
      canvas.remove()
      mirror.root.remove()
    },
  }
}
