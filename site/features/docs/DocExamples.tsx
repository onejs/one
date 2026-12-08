'use client'

import { loadWithRetry } from 'one'
import { type ComponentType, useEffect, useState } from 'react'
import { InlineAppDemo } from '~/features/examples/DemoPopout'
import { DemoShell } from './examples/DemoShell'
import { FieldNotesDemo } from './examples/FieldNotesDemo'

export type DocExampleName =
  | 'buttons-inputs'
  | 'dialog'
  | 'sheet'
  | 'popover'
  | 'menus'
  | 'virtual-list'
  | 'tabs-disclosure'
  | 'code-diff'
  | 'shader-canvas'
  | 'field-notes'
  | 'oneamp-embed'
  | 'tidekeep-embed'

type LazyDemoName = Exclude<DocExampleName, 'field-notes' | 'oneamp-embed' | 'tidekeep-embed'>

const DEMO_META: Record<LazyDemoName, { title: string; note: string; minHeight: number }> = {
  'buttons-inputs': {
    title: 'Interactive controls',
    note: 'Live One.UI.Button, Switch, Checkbox, Slider, ToggleGroup, and Select',
    minHeight: 270,
  },
  dialog: {
    title: 'Dialog and AlertDialog',
    note: 'Adaptive Dialog and confirmation AlertDialog',
    minHeight: 110,
  },
  sheet: {
    title: 'Bottom Sheet',
    note: 'Native detent sheet on iOS and Android; centered slide-up dialog on web',
    minHeight: 110,
  },
  popover: {
    title: 'Popover and Tooltip',
    note: 'Anchored Popover and hover/focus Tooltip in the native top layer',
    minHeight: 110,
  },
  menus: {
    title: 'Native menus and context menus',
    note: 'Keyboard roving focus on web; UIMenu on iOS and NSMenu on macOS',
    minHeight: 130,
  },
  'virtual-list': {
    title: '10,000-row VirtualList',
    note: 'Rendering 10,000 rows with constant DOM/native memory',
    minHeight: 340,
  },
  'tabs-disclosure': {
    title: 'Tabs, Accordion, Presence, and Progress',
    note: 'Interactive One.UI.Tabs, Accordion, Presence, Progress, and Spinner',
    minHeight: 310,
  },
  'code-diff': {
    title: 'Live Code and Diff',
    note: 'Interactive One.UI.Code and One.UI.Diff',
    minHeight: 260,
  },
  'shader-canvas': {
    title: 'Live WGSL Shader and 2D Canvas',
    note: 'Drag sliders to update shader uniforms and Skia/Canvas2D geometry at 60 fps',
    minHeight: 250,
  },
}

const loadedDemos = new Map<LazyDemoName, ComponentType>()

async function loadDemo(name: LazyDemoName): Promise<ComponentType> {
  const cached = loadedDemos.get(name)
  if (cached) return cached

  let Comp: ComponentType
  if (name === 'code-diff') {
    const mod = await loadWithRetry(() => import('./examples/DocExamplesCodeDiff'))
    Comp = mod.CodeDiffDemo
  } else if (name === 'shader-canvas') {
    const mod = await loadWithRetry(() => import('./examples/DocExamplesGraphics'))
    Comp = mod.ShaderCanvasDemo
  } else {
    const mod = await loadWithRetry(() => import('./examples/DocExamplesControls'))
    const map: Record<
      'buttons-inputs' | 'dialog' | 'sheet' | 'popover' | 'menus' | 'virtual-list' | 'tabs-disclosure',
      ComponentType
    > = {
      'buttons-inputs': mod.ButtonsInputsDemo,
      dialog: mod.DialogDemo,
      sheet: mod.SheetDemo,
      popover: mod.PopoverDemo,
      menus: mod.MenusDemo,
      'virtual-list': mod.VirtualListDemo,
      'tabs-disclosure': mod.TabsDisclosureDemo,
    }
    Comp = map[name]
  }
  loadedDemos.set(name, Comp)
  return Comp
}

function LazyDocDemo({ name }: { name: LazyDemoName }) {
  const [Comp, setComp] = useState<ComponentType | null>(() => loadedDemos.get(name) ?? null)

  useEffect(() => {
    let active = true
    const cached = loadedDemos.get(name)
    if (cached) {
      setComp(() => cached)
      return
    }
    loadDemo(name).then((Resolved) => {
      if (active) setComp(() => Resolved)
    })
    return () => {
      active = false
    }
  }, [name])

  if (Comp) {
    return <Comp />
  }

  const meta = DEMO_META[name]
  return (
    <DemoShell title={meta.title} note={meta.note}>
      <div
        style={{
          minHeight: meta.minHeight,
          display: 'flex',
          alignItems: 'center',
          justifyContent: 'center',
          fontSize: 13.5,
          color: 'var(--color10)',
        }}
      >
        Loading interactive preview...
      </div>
    </DemoShell>
  )
}

export function DocExample({ name }: { name: DocExampleName }) {
  if (name === 'field-notes') return <FieldNotesDemo />
  if (name === 'oneamp-embed') return <InlineAppDemo demo="oneamp" height={520} />
  if (name === 'tidekeep-embed') return <InlineAppDemo demo="tidekeep" height={540} />
  return <LazyDocDemo name={name} />
}

export function UIOverviewLiveShowcase() {
  const [tab, setTab] = useState<'controls' | 'dialog' | 'sheet' | 'menus' | 'list' | 'code'>('controls')
  const demoName: LazyDemoName =
    tab === 'controls'
      ? 'buttons-inputs'
      : tab === 'dialog'
        ? 'dialog'
        : tab === 'sheet'
          ? 'sheet'
          : tab === 'menus'
            ? 'menus'
            : tab === 'list'
              ? 'virtual-list'
              : 'code-diff'

  return (
    <div style={{ margin: '20px 0 28px' }}>
      <div
        style={{
          display: 'flex',
          width: 'fit-content',
          maxWidth: '100%',
          gap: 3,
          padding: 3,
          borderRadius: 999,
          background: 'var(--color3)',
          marginBottom: 12,
          overflowX: 'auto',
          scrollbarWidth: 'none',
        }}
        role="tablist"
        aria-label="Live UI preview"
      >
        {[
          { id: 'controls' as const, label: 'Controls' },
          { id: 'dialog' as const, label: 'Dialog' },
          { id: 'sheet' as const, label: 'Sheet' },
          { id: 'menus' as const, label: 'Menu' },
          { id: 'list' as const, label: '10k list' },
          { id: 'code' as const, label: 'Code' },
        ].map((item) => {
          const active = tab === item.id
          return (
            <button
              key={item.id}
              type="button"
              role="tab"
              aria-selected={active}
              onClick={() => setTab(item.id)}
              style={{
                border: 0,
                borderRadius: 999,
                padding: '6px 14px',
                flexShrink: 0,
                whiteSpace: 'nowrap',
                fontSize: 13.5,
                fontWeight: active ? 600 : 500,
                cursor: 'pointer',
                background: active ? 'var(--color1)' : 'transparent',
                color: active ? 'var(--color12)' : 'var(--color11)',
                boxShadow: active ? '0 1px 3px rgba(0,0,0,0.08)' : 'none',
              }}
            >
              {item.label}
            </button>
          )
        })}
      </div>

      <LazyDocDemo name={demoName} />
    </div>
  )
}
