import {
  Component,
  startTransition,
  useEffect,
  useRef,
  useState,
  type CSSProperties,
  type ReactNode,
} from 'react'
import { AppInfo } from '../platform/app-info/index.native'
import { FileSystem } from '../platform/file-system/index.plain.ios'
import { Gestures, useGesture } from '../platform/gestures.native'
import { Profiler, type OneProfilerBudget } from '../platform/profiler/index'
import { ScreenCapture } from '../platform/screen-capture/index.native'
import { Speech } from '../platform/speech/index.native'
import { runWithInput } from '../react-runtime/renderDiagnostics'
import { useSafeAreaFrame, useSafeAreaInsets } from '../router/safeArea'
import * as Dialog from '../ui/Dialog.ios'
import * as Sheet from '../ui/Sheet'
import * as Switch from '../ui/Switch.ios'
import { devMenuEnabled, useDevMenuOptions } from './config'
import { devServerOrigin, submitToDevServer } from './devServerFeedback'
import { recentDevErrors, recordDevError, watchDevErrors } from './errors'
import {
  clearDevRenders,
  elementsUnderMarks,
  recentDevRenders,
  renderHighlightsEnabled,
  setDevRenderCapture,
  setRenderHighlightsEnabled,
} from './inspect'
import { clearSyncRenders, readSyncRenders, recordSyncRender } from './syncRenderJournal'
import type {
  DevFeedbackReport,
  DevFeedbackSubmission,
  DevMenuOptions,
  DevRenderSummary,
} from './types'

declare global {
  var __oneDevMenuOpen: (() => boolean) | undefined
}

type Point = [number, number]
type Shot = { uri: string; width: number; height: number }
type Draft = {
  shot: Shot
  marked: Shot
  marks: { points: Point[] }[]
  route: string
  renders: DevRenderSummary[]
}
type Mode =
  | { kind: 'closed' }
  | { kind: 'menu' }
  | { kind: 'opening-renders' }
  | { kind: 'opening-feedback'; renders: DevRenderSummary[] }
  | { kind: 'renders' }
  | { kind: 'marking'; shot: Shot; route: string; renders: DevRenderSummary[] }
  | { kind: 'closing-marking'; draft: Draft }
  | { kind: 'compose'; draft: Draft; report: DevFeedbackReport }

// marking ends this long after the last stroke
const MARK_IDLE_MS = 1400

// keeps the menu alive when the app's own tree throws during render
class AppBoundary extends Component<{ children: ReactNode }, { failed: boolean }> {
  state = { failed: false }
  static getDerivedStateFromError() {
    return { failed: true }
  }
  componentDidCatch(error: unknown) {
    recordDevError(error)
  }
  render() {
    return this.state.failed ? null : this.props.children
  }
}

function submitter(options: DevMenuOptions) {
  if (options.submitFeedback) return options.submitFeedback
  const origin = devServerOrigin()
  return origin
    ? (submission: DevFeedbackSubmission) => submitToDevServer(origin, submission)
    : null
}

function nextFrame() {
  return new Promise<void>((resolve) => requestAnimationFrame(() => resolve()))
}

export function DevMenuOverlay({
  children,
  route,
}: {
  children: ReactNode
  route: () => string
}) {
  const options = useDevMenuOptions()
  const enabled = devMenuEnabled(options)
  const [mode, setMode] = useState<Mode>({ kind: 'closed' })

  useEffect(() => {
    if (!enabled) return
    watchDevErrors()
    if (process.env.NODE_ENV === 'development')
      globalThis.__oneDevJournalSyncPass = recordSyncRender
    __peachCall('devMenuEnabled', 1)
    globalThis.__oneDevMenuOpen = () => {
      setDevRenderCapture(false)
      runWithInput(() =>
        setMode((current) => (current.kind === 'closed' ? { kind: 'menu' } : current)),
      )
      return true
    }
    return () => {
      globalThis.__oneDevMenuOpen = undefined
      if (process.env.NODE_ENV === 'development') {
        globalThis.__oneDevJournalSyncPass = undefined
        clearSyncRenders()
      }
      setDevRenderCapture(false)
      if (renderHighlightsEnabled()) setRenderHighlightsEnabled(false)
      __peachCall('devMenuEnabled', 0)
    }
  }, [enabled])

  if (!enabled) return children
  const submit = submitter(options)

  const captureForFeedback = async (renders: DevRenderSummary[]) => {
    // let the dismissed menu sheet finish clearing before capturing the app
    await nextFrame()
    await nextFrame()
    const shot = await ScreenCapture.captureWindow()
    setMode({ kind: 'marking', shot, route: route(), renders })
  }

  // the cover dismisses first, so the marks hit-test the app beneath it
  const openComposeAfterDismiss = async (draft: Draft) => {
    setMode({ kind: 'compose', draft, report: await draftReport(draft) })
  }

  return (
    <>
      <AppBoundary>{children}</AppBoundary>
      {(mode.kind === 'menu' ||
        mode.kind === 'opening-renders' ||
        mode.kind === 'opening-feedback') && (
        <MenuSheet
          open={mode.kind === 'menu'}
          onClose={() => setMode({ kind: 'closed' })}
          onDismiss={() => {
            if (mode.kind === 'opening-renders') {
              setMode({ kind: 'renders' })
            } else if (mode.kind === 'opening-feedback') {
              void captureForFeedback(mode.renders).catch((error) => {
                recordDevError(error)
                setMode({ kind: 'closed' })
              })
            }
          }}
          onInspect={() => setMode({ kind: 'opening-renders' })}
          onFeedback={
            submit
              ? () => setMode({ kind: 'opening-feedback', renders: recentDevRenders(10) })
              : undefined
          }
        />
      )}
      {mode.kind === 'renders' && (
        <Sheet.Root open onOpenChange={(next) => !next && setMode({ kind: 'closed' })}>
          <Sheet.Viewport>
            <Sheet.Popup>
              <RenderInspector />
            </Sheet.Popup>
          </Sheet.Viewport>
        </Sheet.Root>
      )}
      {(mode.kind === 'marking' || mode.kind === 'closing-marking') && (
        <MarkingCover
          open={mode.kind === 'marking'}
          shot={mode.kind === 'marking' ? mode.shot : mode.draft.marked}
          onCancel={() => setMode({ kind: 'closed' })}
          onDismiss={() => {
            if (mode.kind === 'closing-marking') {
              void openComposeAfterDismiss(mode.draft).catch((error) => {
                recordDevError(error)
                setMode({ kind: 'closed' })
              })
            }
          }}
          onDone={(marked, marks) => {
            if (mode.kind !== 'marking') return
            setMode({
              kind: 'closing-marking',
              draft: {
                shot: mode.shot,
                marked,
                marks,
                route: mode.route,
                renders: mode.renders,
              },
            })
          }}
        />
      )}
      {mode.kind === 'compose' && submit && (
        <ComposeSheet
          draft={mode.draft}
          report={mode.report}
          submit={submit}
          onClose={() => setMode({ kind: 'closed' })}
        />
      )}
    </>
  )
}

async function draftReport({
  marked,
  marks,
  route,
  renders,
}: Draft): Promise<DevFeedbackReport> {
  const [{ componentOwners }] = await Promise.all([
    import('./componentOwners'),
    nextFrame(),
  ])
  const scheme = matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'light'
  return {
    schema: 1,
    id: `${Date.now().toString(36)}-${Math.random().toString(36).slice(2, 8)}`,
    createdAt: new Date().toISOString(),
    message: '',
    dictated: false,
    route,
    marks,
    elements: elementsUnderMarks(marks, componentOwners),
    errors: recentDevErrors(),
    renders,
    device: {
      platform: 'ios',
      width: innerWidth,
      height: innerHeight,
      scale: devicePixelRatio,
      colorScheme: scheme,
    },
    app: {
      id: AppInfo.applicationId,
      version: AppInfo.version,
      build: AppInfo.build,
    },
    screenshot: { width: marked.width, height: marked.height },
  }
}

const rowStyle: CSSProperties = {
  display: 'flex',
  alignItems: 'center',
  minHeight: 50,
  paddingInline: 20,
  fontFamily: 'system-ui',
  fontSize: 17,
  color: 'light-dark(#000, #fff)',
  background: 'transparent',
  border: 'none',
  textAlign: 'left',
}

const renderInspectorTitle = 'Sync & Slow Renders'

function MenuSheet({
  open,
  onClose,
  onDismiss,
  onInspect,
  onFeedback,
}: {
  open: boolean
  onClose: () => void
  onDismiss: () => void
  onInspect: () => void
  onFeedback?: () => void
}) {
  const [profiling, setProfiling] = useState(false)
  const [overlay, setOverlay] = useState(false)
  const [budget, setBudget] = useState<OneProfilerBudget | null>(null)
  const [highlights, setHighlights] = useState(renderHighlightsEnabled)
  useEffect(() => {
    if (!open) return
    const snapshot = Profiler.snapshot()
    setProfiling(Profiler.isActive())
    setOverlay(snapshot.overlayVisible)
    const { idle, interaction } = snapshot.budget
    setBudget(idle.seconds + interaction.seconds > 0 ? snapshot.budget : null)
  }, [open])
  const rows: { label: string; run: () => void }[] = [
    ...(onFeedback ? [{ label: 'Feedback', run: onFeedback }] : []),
    {
      label: profiling ? 'Stop Performance Profile' : 'Start Performance Profile',
      run: () => {
        if (profiling) Profiler.stop()
        else Profiler.start()
        onClose()
      },
    },
    {
      label: overlay ? 'Hide Performance Overlay' : 'Show Performance Overlay',
      run: () => {
        Profiler.toggleOverlay()
        onClose()
      },
    },
  ]
  return (
    <Sheet.Root
      open={open}
      onOpenChange={(next) => !next && onClose()}
      onOpenChangeComplete={(next) => !next && onDismiss()}
    >
      <Sheet.Viewport>
        <Sheet.Popup>
          <div style={{ paddingBlock: 12, paddingBottom: 56 }}>
            {rows.map((row) => (
              <button key={row.label} type="button" style={rowStyle} onClick={row.run}>
                {row.label}
              </button>
            ))}
            {budget && <PerformanceBudget budget={budget} />}
            <button type="button" style={rowStyle} onClick={() => AppInfo.reload()}>
              Reload
            </button>
            <div style={{ ...rowStyle, justifyContent: 'space-between' }}>
              <span>Render Highlights</span>
              <Switch.Root
                aria-label="Render Highlights"
                checked={highlights}
                onCheckedChange={(next) => {
                  setRenderHighlightsEnabled(next)
                  setHighlights(next)
                }}
              />
            </div>
            <button type="button" style={rowStyle} onClick={onInspect}>
              {renderInspectorTitle}
            </button>
          </div>
          <div style={{ position: 'absolute', right: 20, bottom: 20 }}>
            <OneMark size={26} />
          </div>
        </Sheet.Popup>
      </Sheet.Viewport>
    </Sheet.Root>
  )
}

function PerformanceBudget({ budget }: { budget: OneProfilerBudget }) {
  const state = (name: string, row: OneProfilerBudget['idle']) =>
    `${name} ${row.busyMsPerSec.toFixed(0)} ms/s · ${row.droppedFrames} dropped · ${row.commitsPerSec.toFixed(0)} commits/s`
  return (
    <div
      style={{
        paddingInline: 20,
        paddingBlock: 8,
        fontFamily: 'system-ui',
        fontSize: 13,
        lineHeight: '18px',
        color: 'light-dark(#54545b, #b5b5bc)',
      }}
    >
      <div>{state('Idle', budget.idle)}</div>
      <div>{state('Interaction', budget.interaction)}</div>
      {budget.alarms.map((alarm) => (
        <div
          key={alarm.kind}
          style={{ marginTop: 6, color: 'light-dark(#c93400, #ff9f0a)' }}
        >
          <strong>{alarm.title}</strong> {alarm.detail}
        </div>
      ))}
    </div>
  )
}

function RenderInspector() {
  const [renders, setRenders] = useState(recentDevRenders)
  const [journal, setJournal] = useState(() =>
    process.env.NODE_ENV === 'development' ? readSyncRenders() : null,
  )
  useEffect(() => {
    if (process.env.NODE_ENV !== 'development') return
    let current: ReturnType<typeof readSyncRenders> | undefined
    const id = setInterval(() => {
      const next = readSyncRenders()
      if (next === current) return
      current = next
      startTransition(() => setJournal(next))
    }, 500)
    return () => clearInterval(id)
  }, [])

  const rows = [
    ...renders
      .filter((row) => !journal || row.kind === 'slow')
      .map((row) => ({
        key: JSON.stringify([
          row.name,
          row.hook,
          row.trigger,
          row.kind,
          row.duringInteraction,
        ]),
        name: row.name,
        measure: row.maxMs.toFixed(2) + ' ms max · ' + row.count + '×',
        detail: [
          row.kind === 'sync' ? 'Sync' : 'Slow',
          row.hook,
          row.trigger,
          row.duringInteraction && 'During interaction',
        ]
          .filter(Boolean)
          .join(' · '),
        timing: null,
      })),
    ...(journal?.passes.map((pass) => ({
      key: pass.id,
      name: pass.component,
      measure: pass.count + '×',
      detail: ['Sync', ...pass.causes].join(' · '),
      timing: pass,
    })) ?? []),
  ]
  return (
    <div
      style={{ padding: 20, fontFamily: 'system-ui', color: 'light-dark(#000, #fff)' }}
    >
      <div
        style={{
          display: 'flex',
          justifyContent: 'space-between',
          alignItems: 'center',
          gap: 12,
        }}
      >
        <h2 style={{ margin: 0, fontSize: 22, fontWeight: 600 }}>
          {renderInspectorTitle}
        </h2>
        <button
          type="button"
          style={{
            ...rowStyle,
            paddingInline: 0,
            color: rows.length
              ? 'light-dark(#005ecf, #64aaff)'
              : 'light-dark(#6f6f73, #a5a5a9)',
          }}
          disabled={!rows.length}
          onClick={() => {
            clearDevRenders()
            if (journal) clearSyncRenders()
            startTransition(() => {
              setRenders([])
              if (journal) setJournal(readSyncRenders())
            })
          }}
        >
          Clear
        </button>
      </div>
      {Boolean(journal?.total) && (
        <p
          style={{
            fontSize: 13,
            color: 'light-dark(#54545b, #b5b5bc)',
            marginBlock: '0 8px',
          }}
        >
          {journal?.total} synchronous renders recorded
        </p>
      )}
      {rows.length === 0 ? (
        <p>No sync or slow renders captured.</p>
      ) : (
        rows.map((row) => (
          <div
            key={row.key}
            style={{
              paddingBlock: 10,
              borderBottom: '1px solid light-dark(#e5e5ea, #3a3a3c)',
            }}
          >
            <div
              style={{
                display: 'flex',
                justifyContent: 'space-between',
                alignItems: 'baseline',
                gap: 12,
              }}
            >
              <strong style={{ minWidth: 0, overflowWrap: 'anywhere', fontSize: 17 }}>
                {row.name}
              </strong>
              <span style={{ flexShrink: 0, fontSize: 15 }}>{row.measure}</span>
            </div>
            {row.timing && (
              <div
                style={{
                  fontSize: 13,
                  color:
                    row.timing.renderMs + row.timing.commitMs > 4
                      ? 'light-dark(#a83200, #ff9f0a)'
                      : 'light-dark(#54545b, #b5b5bc)',
                }}
              >
                {row.timing.renderMs.toFixed(2)} ms render ·{' '}
                {row.timing.commitMs.toFixed(2)} ms commit
              </div>
            )}
            <div style={{ fontSize: 13, color: 'light-dark(#54545b, #b5b5bc)' }}>
              {row.detail}
            </div>
          </div>
        ))
      )}
    </div>
  )
}

function strokePath(points: readonly Point[]) {
  if (points.length === 1) {
    const [x, y] = points[0]!
    return `M${x} ${y} L${x} ${y}`
  }
  return points.map(([x, y], index) => `${index ? 'L' : 'M'}${x} ${y}`).join(' ')
}

function createMarkingController({
  setMarks,
  setCapturing,
  onDone,
}: {
  setMarks: (marks: Point[][]) => void
  setCapturing: (capturing: boolean) => void
  onDone: (marked: Shot, marks: { points: Point[] }[]) => void
}) {
  let activePointer: number | null = null
  let drawing: Point[] | null = null
  let strokes: Point[][] = []
  let finishing = false
  let idle: ReturnType<typeof setTimeout> | undefined

  const clearIdle = () => {
    if (idle !== undefined) {
      clearTimeout(idle)
      idle = undefined
    }
  }

  const finish = async () => {
    if (finishing) return
    finishing = true
    clearIdle()
    setCapturing(true)
    await nextFrame()
    await nextFrame()
    try {
      const marked = await ScreenCapture.captureWindow()
      onDone(
        marked,
        strokes.map((points) => ({ points })),
      )
    } catch (error) {
      finishing = false
      setCapturing(false)
      throw error
    }
  }

  const onPointers: NonNullable<Parameters<typeof Gestures.pan>[0]>['onPointers'] = (
    batch,
    gesture,
  ) => {
    if (batch.phase === 'down' && activePointer === null) {
      const point = batch.changed[0]
      if (!point) return
      activePointer = point.id
      gesture.activate()
      clearIdle()
      const stroke: Point[] = [[Math.round(point.x), Math.round(point.y)]]
      drawing = stroke
      strokes = [...strokes, stroke]
      setMarks(strokes)
      return
    }
    const point = batch.changed.find(({ id }) => id === activePointer)
    if (!point) return
    if (batch.phase === 'move') {
      if (!drawing) return
      drawing.push([Math.round(point.x), Math.round(point.y)])
      strokes = [...strokes.slice(0, -1), drawing.slice()]
      setMarks(strokes)
    } else if (batch.phase === 'up') {
      activePointer = null
      drawing = null
      gesture.end()
      clearIdle()
      idle = setTimeout(() => void finish().catch(recordDevError), MARK_IDLE_MS)
    } else if (batch.phase === 'cancel') {
      activePointer = null
      drawing = null
      gesture.fail()
    }
  }

  return { clearIdle, finish, onPointers }
}

function MarkingCover({
  open,
  shot,
  onCancel,
  onDismiss,
  onDone,
}: {
  open: boolean
  shot: Shot
  onCancel: () => void
  onDismiss: () => void
  onDone: (marked: Shot, marks: { points: Point[] }[]) => void
}) {
  const insets = useSafeAreaInsets()
  const frame = useSafeAreaFrame()
  const [marks, setMarks] = useState<Point[][]>([])
  const [capturing, setCapturing] = useState(false)
  const [controller] = useState(() =>
    createMarkingController({ setMarks, setCapturing, onDone }),
  )

  useEffect(() => () => controller.clearIdle(), [controller])

  // native core-abi does not dispatch DOM pointerdown/move/up events reliably across
  // sheets and gesture policies, so strokes come through a manual-activation pan recognizer.
  const drawGesture = useGesture(
    open && !capturing
      ? Gestures.pan({
          manualActivation: true,
          cancelsWhenOutside: false,
          onPointers: controller.onPointers,
        })
      : undefined,
  )

  return (
    <Dialog.Root
      open={open}
      presentation="cover"
      onOpenChange={(next) => {
        if (!next) {
          controller.clearIdle()
          onCancel()
        }
      }}
      onOpenChangeComplete={(next) => !next && onDismiss()}
    >
      <Dialog.Viewport>
        <Dialog.Popup>
          {/* the cover lays its content out inside the safe area, so the layer reaches
              back out to the window edges and strokes are kept in window points */}
          <div
            style={{
              position: 'absolute',
              top: -insets.top,
              left: -insets.left,
              width: frame.width,
              height: frame.height,
            }}
          >
            <div
              ref={drawGesture}
              style={{
                position: 'absolute',
                inset: 0,
                touchAction: 'none',
              }}
            >
              <img
                src={shot.uri}
                alt=""
                style={{
                  position: 'absolute',
                  inset: 0,
                  width: '100%',
                  height: '100%',
                  pointerEvents: 'none',
                }}
              />
              <svg
                width={frame.width}
                height={frame.height}
                viewBox={`0 0 ${frame.width} ${frame.height}`}
                style={{ position: 'absolute', inset: 0, pointerEvents: 'none' }}
              >
                {marks.map((stroke, index) => (
                  <path
                    key={index}
                    d={strokePath(stroke)}
                    fill="none"
                    stroke="#ff2d55"
                    strokeWidth={5}
                    strokeLinecap="round"
                    strokeLinejoin="round"
                  />
                ))}
              </svg>
            </div>
            {!capturing && (
              <div
                style={{
                  position: 'absolute',
                  top: insets.top + 8,
                  left: 0,
                  right: 0,
                  display: 'flex',
                  justifyContent: 'center',
                  pointerEvents: 'none',
                }}
              >
                <div
                  style={{
                    pointerEvents: 'auto',
                    display: 'flex',
                    alignItems: 'center',
                    gap: 12,
                    paddingBlock: 8,
                    paddingInline: 16,
                    borderRadius: 999,
                    background: 'rgba(28,28,30,0.94)',
                    color: '#fff',
                    fontSize: 15,
                  }}
                >
                  <span>Mark what's wrong</span>
                  {marks.length > 0 && (
                    <button
                      type="button"
                      style={{
                        color: '#0a84ff',
                        background: 'none',
                        border: 'none',
                        fontSize: 15,
                        fontWeight: 600,
                      }}
                      onClick={() => void controller.finish().catch(recordDevError)}
                    >
                      Done
                    </button>
                  )}
                  <button
                    type="button"
                    style={{
                      color: '#ff9f0a',
                      background: 'none',
                      border: 'none',
                      fontSize: 15,
                    }}
                    onClick={() => {
                      controller.clearIdle()
                      onCancel()
                    }}
                  >
                    Cancel
                  </button>
                </div>
              </div>
            )}
          </div>
        </Dialog.Popup>
      </Dialog.Viewport>
    </Dialog.Root>
  )
}

function ComposeSheet({
  draft,
  report,
  submit,
  onClose,
}: {
  draft: Draft
  report: DevFeedbackReport
  submit: (submission: DevFeedbackSubmission) => Promise<void>
  onClose: () => void
}) {
  const [message, setMessage] = useState('')
  const [dictated, setDictated] = useState(false)
  const [listening, setListening] = useState(false)
  const [state, setState] = useState<'editing' | 'sending' | 'failed'>('editing')
  const session = useRef<{ stop(): void; abort(): void } | null>(null)
  useEffect(() => () => session.current?.abort(), [])

  const toggleDictation = async () => {
    if (session.current) {
      session.current.stop()
      return
    }
    const permission = await Speech.requestPermissions()
    if (!permission.granted) return
    const before = message ? message.trimEnd() + ' ' : ''
    setListening(true)
    setDictated(true)
    session.current = Speech.start({}, (event) => {
      if (event.transcript) setMessage(before + event.transcript)
      if (event.type === 'end' || event.type === 'error') {
        session.current = null
        setListening(false)
      }
    })
  }

  const send = async () => {
    session.current?.stop()
    setState('sending')
    try {
      const screenshot = await new FileSystem.File(draft.marked.uri).bytes()
      await submit({
        report: { ...report, message: message.trim(), dictated },
        screenshot,
      })
      onClose()
    } catch (error) {
      recordDevError(error)
      setState('failed')
    }
  }

  const aspect = draft.marked.height / draft.marked.width
  return (
    <Sheet.Root open onOpenChange={(next) => !next && onClose()}>
      <Sheet.Viewport>
        <Sheet.Popup>
          <div style={{ display: 'flex', flexDirection: 'column', gap: 14, padding: 20 }}>
            <div style={{ display: 'flex', gap: 14, alignItems: 'flex-start' }}>
              <img
                src={draft.marked.uri}
                alt=""
                style={{ width: 96, height: 96 * aspect, borderRadius: 10 }}
              />
              <textarea
                value={message}
                placeholder="What's wrong?"
                onChange={(event) => setMessage(event.target.value)}
                style={{
                  flex: 1,
                  minHeight: 96 * aspect,
                  fontSize: 17,
                  color: 'light-dark(#000, #fff)',
                  background: 'transparent',
                  border: 'none',
                }}
              />
            </div>
            <div style={{ display: 'flex', gap: 12 }}>
              <button
                type="button"
                aria-label={listening ? 'Stop dictation' : 'Dictate'}
                onClick={() => void toggleDictation().catch(recordDevError)}
                style={{
                  ...pillStyle,
                  background: listening ? '#ff3b30' : 'light-dark(#e5e5ea, #3a3a3c)',
                  color: listening ? '#fff' : 'light-dark(#000, #fff)',
                }}
              >
                {listening ? 'Listening' : 'Dictate'}
              </button>
              <button
                type="button"
                disabled={
                  state === 'sending' || (!message.trim() && !report.marks.length)
                }
                onClick={() => void send()}
                style={{ ...pillStyle, flex: 1, background: '#007aff', color: '#fff' }}
              >
                {state === 'sending' ? 'Sending' : state === 'failed' ? 'Retry' : 'Send'}
              </button>
            </div>
          </div>
        </Sheet.Popup>
      </Sheet.Viewport>
    </Sheet.Root>
  )
}

const pillStyle: CSSProperties = {
  display: 'flex',
  alignItems: 'center',
  justifyContent: 'center',
  height: 48,
  paddingInline: 20,
  borderRadius: 24,
  border: 'none',
  fontSize: 17,
  fontWeight: 600,
}

function OneMark({ size }: { size: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 590 590">
      <circle fill="#eab308" cx="295" cy="295" r="295" />
      <circle fill="#FFFFFF" cx="311" cy="230" r="110" />
      <path
        fill="#000000"
        d="M299.32294,286 L339.7951,281.25 C342.598367,279.138889 344,276.324074 344,272.805556 C344,269.287037 342.247958,267 338.743875,265.944444 L329.282851,265.944444 L321.398664,178.333333 C320.347439,173.055556 318.244989,172 312.988864,172 C307.732739,172 305.63029,173.583333 304.053452,175.166667 C302.476615,176.75 302.476615,182.555556 301.951002,183.611111 C301.42539,184.666667 291.438753,188.361111 287.759465,189.944444 C284.080178,191.527778 284.080178,201.555556 287.759465,203.666667 C291.438753,205.777778 298.271715,202.083333 301.42539,204.722222 L307.207127,267.527778 C299.339925,268.871363 294.784617,270.102844 293.541203,271.222222 C291.676081,272.901289 290.91314,274.388889 291.438753,279.666667 C291.789161,283.185185 294.417223,285.296296 299.32294,286 Z"
      />
    </svg>
  )
}
