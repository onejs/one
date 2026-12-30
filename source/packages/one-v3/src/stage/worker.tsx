import { withNativeStylesheets } from '@one/runtime/one/native-stylesheets'
import { sampleValuesOnFrames } from '@one/runtime/value/client'
import { accessibilityAttributes } from '@one/runtime/web/accessibility-record'
import {
  AccessibilityFlag,
  FocusOrigin,
  HoverPhase,
  Personality,
  type PeachCore,
  type PeachDevice,
  type PeachHtmlGeometry,
} from '@one/runtime/web/coreContract'
import { installDOMFilePicker } from '@one/runtime/web/dom-file'
import { inputType } from '@one/runtime/web/dom-input'
import { domDisabled } from '@one/runtime/web/dom-state'
import { readDOMText, TextCommand, writeDOMSelection } from '@one/runtime/web/dom-text'
import { installDOMGlobals } from '@one/runtime/web/dom-window'
import {
  createRoot,
  onReactRenderError,
  type PeachInstance,
  type PeachRoot,
} from '@one/runtime/web/react-client'
import { compositionEvents, textEditTypes } from '@one/runtime/web/text-contract'
import { closurePainter } from '@one/runtime/web/wasm-core'
import { attachWasmFocus, attachWasmHtml } from '@one/runtime/web/wasm-html'
import { PointerPhase } from '../platform/gesture/gestureContract'
import { ShaderRasterContext, shaderRasterScheme } from '../platform/ShaderSurface'
import { installSkinFrameCapture } from '../skin/frameSwap'
import { SkinSoundContext } from '../skin/useSkinCues'
import { connectStageAudio } from './audioWorker'
import { canvasRasterScheme, stageGPUCanvases } from './gpuCanvases'
import { mountScreenEffect, type StageScreenEffect } from './screenEffect'
import { stageShaders } from './shaders'
import { stageSkinRipple } from './skinRipple'
import type { SkinSound } from '../skin/types'
import type { FromStage, StageAccessible, StageSize, ToStage } from './protocol'
import type { ReactNode } from 'react'

export type { StageScreenEffect } from './screenEffect'

// the stage worker: the full core (layout, cascade, Skia, text, input and
// motion) in wasm behind the core's own DOM, so the app renders exactly as it
// does on the native hosts and never touches the page

export type StageRuntime = {
  // the core's Stage wasm (core-abi/closure/build.ts wasm stage)
  wasm: string
  // the faces the core draws text with; the first is the default family
  fonts: readonly { src: string; family?: string }[]
  effect?: StageScreenEffect
}

type WorkerScope = {
  postMessage(message: FromStage): void
  addEventListener(
    type: 'message',
    listener: (event: MessageEvent<ToStage>) => void,
  ): void
}

function isWorkerScope(scope: object): scope is WorkerScope {
  return 'postMessage' in scope && 'addEventListener' in scope
}

async function loadAsset(url: string) {
  const response = await fetch(url).catch((cause: unknown) => {
    throw new Error(`Stage asset ${url} could not be fetched`, { cause })
  })
  if (!response.ok) throw new Error(`Stage asset ${url} (HTTP ${response.status})`)
  return response.arrayBuffer()
}

// the page's messages for the app, held until the app first listens
const appListeners = new Set<(data: unknown) => void>()
const heldForApp: unknown[] = []

export function onStageMessage(listener: (data: unknown) => void): () => void {
  appListeners.add(listener)
  for (const data of heldForApp.splice(0)) listener(data)
  return () => void appListeners.delete(listener)
}

function deliverToApp(data: unknown) {
  if (!appListeners.size) heldForApp.push(data)
  for (const listener of appListeners) listener(data)
}

// attributes that name other elements by id; the mirror carries names instead
const RELATIONS = new Set([
  'id',
  'aria-labelledby',
  'aria-describedby',
  'aria-controls',
  'aria-activedescendant',
  'aria-owns',
  'aria-errormessage',
])

function textEditor(
  instance: PeachInstance,
  attributes: Record<string, string>,
): StageAccessible['editor'] {
  const { dom } = instance
  if (dom?.tag !== 'input' && dom?.tag !== 'textarea') return
  const field = readDOMText(instance)
  if (!field) return
  const { props, tag } = dom
  if (tag === 'input') attributes.type = inputType(props.type)
  if (props.multiple) attributes.multiple = ''
  if (domDisabled(instance)) attributes.disabled = ''
  if (instance.readOnly) attributes.readonly = ''
  if (Number(props.maxLength) >= 0) attributes.maxlength = String(props.maxLength)
  for (const [name, value] of Object.entries({
    placeholder: props.placeholder,
    inputmode: instance.inputMode || undefined,
    enterkeyhint: instance.enterKeyHint || undefined,
    autocomplete: props.autoComplete,
    autocapitalize: props.autoCapitalize,
    autocorrect: props.autoCorrect,
    spellcheck: props.spellCheck,
  })) {
    if (value !== undefined) attributes[name] = String(value)
  }
  const { value, selection } = field
  return { tag, state: { value, selection } }
}

function accessibleTree(
  root: PeachRoot,
  core: PeachCore & PeachHtmlGeometry,
  textNodes: Set<number>,
) {
  const uncovered = new Set(textNodes)
  const nodes: StageAccessible[] = root
    .accessibility()
    .map(({ node, parent, accessibility, details, text }) => {
      const isEditor = uncovered.delete(node)
      const instance = root.getNode(node)
      const attributes: Record<string, string> = {}
      if (accessibility)
        for (const [key, value] of Object.entries(accessibilityAttributes(accessibility)))
          if (value !== undefined && !RELATIONS.has(key)) attributes[key] = value
      const testId = instance?.dom?.props['data-testid']
      if (typeof testId === 'string') attributes['data-testid'] = testId
      if (details?.name) attributes['aria-label'] = details.name
      if (details?.description) attributes['aria-description'] = details.description
      return {
        node,
        parent,
        attributes,
        text,
        editor: isEditor && instance ? textEditor(instance, attributes) : undefined,
        activate: !!((accessibility?.flags ?? 0) & AccessibilityFlag.activate),
        rect: core.nodeBoundingClientRect(node),
      } satisfies StageAccessible
    })
  // a field can be focusable while its subtree is hidden from assistive technology
  for (const node of uncovered) {
    const instance = root.getNode(node)
    if (!instance) {
      textNodes.delete(node)
      continue
    }
    const attributes = { 'aria-hidden': 'true' }
    const editor = textEditor(instance, attributes)
    if (editor)
      nodes.push({
        node,
        attributes,
        editor,
        activate: false,
        rect: core.nodeBoundingClientRect(node),
      })
  }
  return nodes
}

export function runStage(app: () => ReactNode, runtime: StageRuntime) {
  const scope: object = globalThis
  if (!isWorkerScope(scope)) throw new Error('runStage runs in a worker')
  const send = (message: FromStage) => scope.postMessage(message)
  const playSound = (sound: SkinSound) =>
    send({
      type: 'skin-sound',
      sound: { ...sound, src: new URL(sound.src, location.href).href },
    })
  const pending: ToStage[] = []
  const queue = (message: ToStage) => {
    pending.push(message)
  }
  let receive = queue
  const picks = new Map<number, (files: File[] | null) => void>()
  let pickId = 0
  scope.addEventListener('message', (event) =>
    event.data.type === 'app' ? deliverToApp(event.data.data) : receive(event.data),
  )

  async function start(canvas: OffscreenCanvas, size: StageSize, reducedMotion: boolean) {
    const [{ createWasmCore }, wasm, ...faces] = await Promise.all([
      import('@one/runtime/web/standalone-wasm-link'),
      loadAsset(runtime.wasm),
      ...runtime.fonts.map(async (font) => ({
        ...font,
        bytes: new Uint8Array(await loadAsset(font.src)),
      })),
    ])
    const core = attachWasmFocus(
      attachWasmHtml(
        await createWasmCore(wasm, (abi) => ({
          ...closurePainter(abi),
          loadImage: (_resource: number, url: string) =>
            url.startsWith(shaderRasterScheme) || url.startsWith(canvasRasterScheme)
              ? Promise.resolve()
              : undefined,
        })),
      ),
    )
    const mountShader = stageShaders(core.imagePixels)
    for (const face of faces) await core.font(face.bytes, face.family)
    let device: PeachDevice = {
      personality: Personality.none,
      width: size.width,
      height: size.height,
      scale: size.scale,
      safeTop: 0,
      safeRight: 0,
      safeBottom: 0,
      safeLeft: 0,
      cornerRadii: [0, 0, 0, 0],
      dark: false,
    }
    const surface = core.createSurface(device)
    const { gpuCanvas, resetGPUCanvas, releaseGPUCanvas, presentGPUCanvases } =
      stageGPUCanvases(core, surface)
    const viewportListeners = new Set<() => void>()
    const { mediaMatch } = core
    if (!mediaMatch) throw new Error('the stage core has no media query match')
    const dirtyEditors = new Set<number>()
    const textNodes = new Set<number>()
    const { domText } = core
    const viewport = Object.assign(core, {
      gpuCanvas,
      resetGPUCanvas,
      releaseGPUCanvas,
      mediaMatch,
      domText(node: number, command: number, request: Uint8Array, reply: Uint8Array) {
        const needed = domText?.(node, command, request, reply) ?? 0
        if (needed && command !== TextCommand.read) dirtyEditors.add(node)
        if (command === TextCommand.configure && needed) textNodes.add(node)
        if (command === TextCommand.clear) textNodes.delete(node)
        return needed
      },
      openLink: (href: string) => void href,
      styleViewport: () => ({ ...device }),
      observeStyleViewport(change: () => void) {
        viewportListeners.add(change)
        return () => void viewportListeners.delete(change)
      },
    })
    const root = createRoot(core, surface)
    // an uncaught render error unmounts the app, so the page reports it
    onReactRenderError((error, caught) => {
      if (!caught)
        send({
          type: 'error',
          message:
            error instanceof Error ? (error.stack ?? error.message) : String(error),
        })
    })
    installDOMGlobals(viewport)
    installDOMFilePicker(
      (accept, multiple) =>
        new Promise((resolve) => {
          const id = ++pickId
          picks.set(id, resolve)
          send({ type: 'pick-files', id, accept: [...accept], multiple })
        }),
    )
    sampleValuesOnFrames((sample) => requestAnimationFrame(sample))
    // the page mirrors the accessibility tree after each commit or resize
    let mirrored = -1
    let rendered = false
    let tree = ''
    let editorBounds: StageAccessible[] = []
    let revision = 0
    let focusRevision = 0
    let mirroredFocus: number | null = null
    let mirroredFocusRevision = 0
    const context = canvas.getContext('2d')
    if (!context) throw new Error('the stage canvas has no 2d context')
    const ripple = stageSkinRipple(context)
    ripple.setReducedMotion(reducedMotion)
    installSkinFrameCapture(ripple.capture)
    let postProcess: Awaited<ReturnType<typeof mountScreenEffect>>
    let pointer: { x: number; y: number } | undefined
    if (runtime.effect)
      void mountScreenEffect(context, runtime.effect).then(
        (present) => {
          postProcess = present
        },
        (error: unknown) => {
          send({
            type: 'error',
            message: error instanceof Error ? error.message : String(error),
          })
        },
      )
    const resize = (next: StageSize) => {
      device = { ...device, ...next }
      canvas.width = Math.round(next.width * next.scale)
      canvas.height = Math.round(next.height * next.scale)
      core.setDevice(surface, device)
      for (const listener of viewportListeners) listener()
      mirrored = -1
    }
    resize(size)
    // the stage is the page: its body fills the canvas edge to edge
    root.render(
      withNativeStylesheets(
        <>
          <style>{'html,body{margin:0;overflow:hidden}'}</style>
          <ShaderRasterContext value={mountShader}>
            <SkinSoundContext value={playSound}>{app()}</SkinSoundContext>
          </ShaderRasterContext>
        </>,
      ),
    )

    receive = (message) => {
      if (message.type === 'audio') receiveAudio?.(message)
      else if (message.type === 'picked-files') {
        picks.get(message.id)?.(message.files)
        picks.delete(message.id)
      } else if (message.type === 'resize') resize(message)
      else if (message.type === 'hit-test') {
        const hit = core.hitTest?.(message.x, message.y, surface)
        const target = root.getNode(message.node)
        send({
          type: 'hit-test',
          id: message.id,
          hit:
            !!target && hit !== undefined && target.contains(root.getNode(hit) ?? null),
        })
      } else if (message.type === 'reduced-motion')
        ripple.setReducedMotion(message.enabled)
      else if (message.type === 'pointer') {
        pointer = message.phase === PointerPhase.cancel ? undefined : message
        core.pointer(
          surface,
          message.phase,
          message.pointer,
          message.x,
          message.y,
          message.time,
        )
      } else if (message.type === 'hover') {
        pointer = message.exit ? undefined : message
        core.hover(
          surface,
          message.exit ? HoverPhase.exit : HoverPhase.move,
          message.pointer,
          message.x,
          message.y,
          message.time,
        )
      } else if (message.type === 'wheel')
        core.wheel(surface, message.x, message.y, message.dx, message.dy, message.time)
      else if (message.type === 'key') core.key?.(surface, message.key, message.hostText)
      else if (message.type === 'activate') core.activateAccessibility?.(message.node)
      else if ('revision' in message) {
        revision = message.revision
        const { node } = message
        const instance = root.getNode(node)
        if (message.type === 'text-focus') {
          focusRevision = revision
          if (message.focused ? instance : root.activeElement?.node === node)
            core.focus?.(surface, message.focused ? node : 0, FocusOrigin.native)
        } else if (instance) {
          dirtyEditors.add(node)
          if (message.type === 'text-edit') {
            const { value, selection } = message.state
            core.domTextDidEdit(
              node,
              value,
              selection?.start ?? value.length,
              selection?.end ?? value.length,
              textEditTypes.indexOf(message.kind),
              message.data,
            )
          } else if (message.type === 'text-composition') {
            core.domTextComposition(
              node,
              textEditTypes.length + compositionEvents.indexOf(message.phase),
              message.data,
            )
          }
          const selection = message.type === 'text-selection' ? message.selection : null
          if (selection && readDOMText(instance)?.selection)
            writeDOMSelection(
              instance,
              selection.start,
              selection.end,
              selection.direction,
            )
        }
      }
    }
    for (const message of pending) receive(message)
    pending.length = 0

    // every display frame advances the core and presents its raster
    const tick = (time: number) => {
      presentGPUCanvases()
      core.frame(surface, time)
      root.dispatch(core.drainEvents())
      if (
        root.commits !== mirrored ||
        editorBounds.some(({ node, rect }) => {
          const { x, y, width, height } = core.nodeBoundingClientRect(node)
          return (
            x !== rect.x || y !== rect.y || width !== rect.width || height !== rect.height
          )
        })
      ) {
        // ready means the app's first render committed, so a test sees its content
        if (!rendered && root.commits > 0) {
          rendered = true
          send({ type: 'ready' })
        }
        mirrored = root.commits
        const nodes = accessibleTree(root, core, textNodes)
        editorBounds = nodes.filter((item) => item.editor)
        const next = JSON.stringify(nodes)
        if (next !== tree) {
          tree = next
          send({ type: 'accessibility', nodes, revision })
          dirtyEditors.clear()
        }
      }
      for (const node of dirtyEditors) {
        const instance = root.getNode(node)
        const state = instance && readDOMText(instance)
        if (state) {
          const { value, selection } = state
          send({ type: 'text-state', node, state: { value, selection }, revision })
        }
      }
      dirtyEditors.clear()
      const focused = root.activeElement?.node ?? null
      if (focused !== mirroredFocus || focusRevision !== mirroredFocusRevision) {
        mirroredFocus = focused
        mirroredFocusRevision = focusRevision
        send({ type: 'focus', node: focused, revision })
      }
      const pixels = core.pixels(surface)
      if (pixels.byteLength === canvas.width * canvas.height * 4) {
        const image = new ImageData(
          new Uint8ClampedArray(pixels.buffer, pixels.byteOffset, pixels.byteLength),
          canvas.width,
          canvas.height,
        )
        let shaded = false
        if (postProcess) {
          const x = pointer ? pointer.x / device.width : -1
          const y = pointer ? pointer.y / device.height : -1
          const inside = x >= 0 && x <= 1 && y >= 0 && y <= 1
          shaded = postProcess(image, time, inside ? x : -1, inside ? y : -1)
        }
        if (!shaded) context.putImageData(image, 0, 0)
        ripple.present(time)
      }
      requestAnimationFrame(tick)
    }
    requestAnimationFrame(tick)
  }

  let receiveAudio: ReturnType<typeof connectStageAudio> | undefined
  receive = (message) => {
    if (message.type !== 'start') return queue(message)
    receive = queue
    receiveAudio = connectStageAudio(send, message.supportsAudioSampling)
    start(message.canvas, message, message.reducedMotion).catch((error: unknown) => {
      receive = () => {}
      pending.length = 0
      send({
        type: 'error',
        message: error instanceof Error ? (error.stack ?? error.message) : String(error),
      })
    })
  }
}
