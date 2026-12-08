'use client'

import {
  Accordion,
  AlertDialog,
  Button,
  Checkbox,
  ContextMenu,
  Dialog,
  Menu,
  Popover,
  Presence,
  Progress,
  Select,
  Sheet,
  Slider,
  Spinner,
  Switch,
  Tabs,
  Toggle,
  ToggleGroup,
  Tooltip,
  VirtualList,
} from 'one/ui'
import { useMemo, useRef, useState } from 'react'
import { DemoShell, fieldInput, pillBtn, solidBtn } from './DemoShell'

const PRESENTATION_LABELS = {
  adaptive: 'Adaptive',
  card: 'Card',
  sheet: 'Sheet',
} as const

export function ButtonsInputsDemo() {
  const [name, setName] = useState('One Studio')
  const [alerts, setAlerts] = useState(true)
  const [compact, setCompact] = useState(false)
  const [scale, setScale] = useState(100)
  const [align, setAlign] = useState<string[]>(['center'])
  const [channel, setChannel] = useState('stable')
  const [savedAt, setSavedAt] = useState<string | null>(null)

  return (
    <DemoShell
      title="Interactive controls"
      note="Live One.UI.Button, Switch, Checkbox, Slider, ToggleGroup, and Select"
      actions={
        <Button
          {...solidBtn}
          onClick={() => setSavedAt(`Saved "${name}" (${channel}, ${scale}%)`)}
        >
          Save settings
        </Button>
      }
    >
      <div
        style={{
          display: 'grid',
          gridTemplateColumns: 'repeat(auto-fit, minmax(220px, 1fr))',
          gap: 16,
        }}
      >
        <div style={{ display: 'flex', flexDirection: 'column', gap: 6 }}>
          <label
            htmlFor="demo-app-name"
            style={{ fontSize: 13, fontWeight: 500, color: 'var(--color11)' }}
          >
            Workspace name
          </label>
          <input
            id="demo-app-name"
            {...fieldInput}
            value={name}
            onChange={(e) => setName(e.target.value)}
            placeholder="Workspace name"
          />
        </div>

        <div style={{ display: 'flex', flexDirection: 'column', gap: 6 }}>
          <span
            id="demo-channel-label"
            style={{ fontSize: 13, fontWeight: 500, color: 'var(--color11)' }}
          >
            Release channel
          </span>
          <Select.Root value={channel} onValueChange={(v) => v && setChannel(v)}>
            <Select.Trigger
              aria-label="Release channel"
              style={{
                display: 'flex',
                alignItems: 'center',
                justifyContent: 'space-between',
                height: 36,
                padding: '0 12px',
                borderRadius: 10,
                border: '1px solid var(--borderColor)',
                background: 'var(--color1)',
                color: 'var(--color12)',
                fontSize: 14,
                cursor: 'pointer',
              }}
            >
              <Select.Value placeholder="Choose channel" />
              <Select.Icon>▾</Select.Icon>
            </Select.Trigger>
            <Select.Popup className="one-popup demo-select-popup">
              <Select.List style={{ display: 'flex', flexDirection: 'column', gap: 2 }}>
                {[
                  { value: 'stable', label: 'Stable' },
                  { value: 'beta', label: 'Beta' },
                  { value: 'canary', label: 'Canary' },
                ].map((item) => (
                  <Select.Item key={item.value} value={item.value} className="demo-menu-item">
                    <Select.ItemText>{item.label}</Select.ItemText>
                  </Select.Item>
                ))}
              </Select.List>
            </Select.Popup>
          </Select.Root>
        </div>
      </div>

      <div
        style={{
          display: 'grid',
          gridTemplateColumns: 'repeat(auto-fit, minmax(220px, 1fr))',
          gap: 16,
          alignItems: 'center',
          paddingTop: 4,
        }}
      >
        <div
          style={{
            display: 'flex',
            alignItems: 'center',
            justifyContent: 'space-between',
            gap: 12,
          }}
        >
          <span style={{ fontSize: 14, color: 'var(--color12)' }}>Push notifications</span>
          <Switch.Root
            checked={alerts}
            onCheckedChange={setAlerts}
            aria-label="Push notifications"
            className="demo-switch-root"
          >
            <Switch.Thumb className="demo-switch-thumb" />
          </Switch.Root>
        </div>

        <label style={{ display: 'inline-flex', alignItems: 'center', gap: 10, cursor: 'pointer' }}>
          <Checkbox.Root
            checked={compact}
            onCheckedChange={setCompact}
            aria-label="Compact density"
            className="demo-checkbox-root"
          >
            <Checkbox.Indicator className="demo-checkbox-indicator">✓</Checkbox.Indicator>
          </Checkbox.Root>
          <span style={{ fontSize: 14, color: 'var(--color12)' }}>Compact density</span>
        </label>
      </div>

      <div style={{ display: 'flex', flexDirection: 'column', gap: 8 }}>
        <div
          style={{
            display: 'flex',
            justifyContent: 'space-between',
            fontSize: 13,
            color: 'var(--color11)',
          }}
        >
          <span>Type scale</span>
          <span style={{ fontVariantNumeric: 'tabular-nums' }}>
            {scale}%
          </span>
        </div>
        <Slider.Root
          value={scale}
          min={80}
          max={140}
          step={5}
          onValueChange={(next) => setScale(Array.isArray(next) ? next[0] : next)}
          style={{ position: 'relative', height: 24, display: 'flex', alignItems: 'center' }}
        >
          <Slider.Control
            style={{
              position: 'relative',
              width: '100%',
              height: 24,
              display: 'flex',
              alignItems: 'center',
              cursor: 'pointer',
            }}
          >
            <Slider.Track
              style={{
                position: 'relative',
                width: '100%',
                height: 4,
                borderRadius: 999,
                background: 'var(--color4)',
              }}
            >
              <Slider.Indicator
                style={{
                  position: 'absolute',
                  top: 0,
                  bottom: 0,
                  borderRadius: 999,
                  background: 'var(--color12)',
                }}
              />
              <Slider.Thumb
                aria-label="Type scale"
                style={{
                  width: 18,
                  height: 18,
                  borderRadius: 999,
                  background: 'var(--color1)',
                  border: '2px solid var(--color12)',
                  boxShadow: '0 2px 6px rgba(0,0,0,0.18)',
                  top: -7,
                }}
              />
            </Slider.Track>
          </Slider.Control>
        </Slider.Root>
      </div>

      <div
        style={{
          display: 'flex',
          alignItems: 'center',
          justifyContent: 'space-between',
          gap: 12,
          flexWrap: 'wrap',
        }}
      >
        <ToggleGroup
          value={align}
          onValueChange={(v) => v.length && setAlign(v)}
          aria-label="Alignment"
          style={{
            display: 'inline-flex',
            gap: 2,
            padding: 3,
            borderRadius: 10,
            background: 'var(--color3)',
          }}
        >
          {['left', 'center', 'right'].map((item) => (
            <Toggle key={item} value={item} className="demo-toggle-item">
              {item[0].toUpperCase() + item.slice(1)}
            </Toggle>
          ))}
        </ToggleGroup>

        <span style={{ fontSize: 13, color: 'var(--color10)' }}>
          {savedAt ?? `${name}, ${channel}, ${alerts ? 'alerts on' : 'muted'}, ${align[0]}`}
        </span>
      </div>
    </DemoShell>
  )
}

export function DialogDemo() {
  const [dialogOpen, setDialogOpen] = useState(false)
  const [presentation, setPresentation] = useState<'adaptive' | 'card' | 'sheet'>('adaptive')
  const [alertOpen, setAlertOpen] = useState(false)
  const [status, setStatus] = useState('Click a trigger to open a Dialog or AlertDialog.')

  return (
    <DemoShell
      title="Dialog and AlertDialog"
      note="Adaptive Dialog and confirmation AlertDialog"
      actions={
        <div
          style={{
            display: 'inline-flex',
            gap: 2,
            padding: 2,
            borderRadius: 999,
            background: 'var(--color3)',
          }}
        >
          {(['adaptive', 'card', 'sheet'] as const).map((mode) => (
            <button
              key={mode}
              type="button"
              onClick={() => setPresentation(mode)}
              style={{
                border: 0,
                borderRadius: 999,
                padding: '3px 10px',
                fontSize: 12,
                fontWeight: 500,
                cursor: 'pointer',
                background: presentation === mode ? 'var(--color1)' : 'transparent',
                color: presentation === mode ? 'var(--color12)' : 'var(--color11)',
              }}
            >
              {PRESENTATION_LABELS[mode]}
            </button>
          ))}
        </div>
      }
    >
      <div style={{ display: 'flex', flexWrap: 'wrap', gap: 10 }}>
        <Dialog.Root
          open={dialogOpen}
          onOpenChange={setDialogOpen}
          presentation={presentation}
        >
          <Dialog.Trigger {...solidBtn}>
            Open Dialog ({PRESENTATION_LABELS[presentation]})
          </Dialog.Trigger>
          <Dialog.Viewport className="demo-dialog-viewport">
            <Dialog.Backdrop className="demo-dialog-backdrop" />
            <Dialog.Popup className="demo-dialog-popup">
              <Dialog.Title
                style={{ margin: 0, fontSize: 18, fontWeight: 600, color: 'var(--color12)' }}
              >
                Publish release v3.0
              </Dialog.Title>
              <Dialog.Description
                style={{
                  margin: '8px 0 18px',
                  fontSize: 14.5,
                  lineHeight: '22px',
                  color: 'var(--color10)',
                }}
              >
                With{' '}
                <code
                  style={{
                    fontFamily: 'var(--font-mono)',
                    fontSize: '0.88em',
                    padding: '1px 5px',
                    borderRadius: 5,
                    background: 'var(--inline-code-bg)',
                    color: 'var(--color12)',
                  }}
                >
                  presentation=&quot;{presentation}&quot;
                </code>
                , this renders as a UIKit form sheet on iOS, a card on desktop web, and a bottom
                sheet on narrow viewports.
              </Dialog.Description>
              <div style={{ display: 'flex', justifyContent: 'flex-end', gap: 8 }}>
                <Dialog.Close {...pillBtn}>Cancel</Dialog.Close>
                <Button
                  {...solidBtn}
                  onClick={() => {
                    setDialogOpen(false)
                    setStatus(`Confirmed Dialog (${PRESENTATION_LABELS[presentation]})`)
                  }}
                >
                  Publish
                </Button>
              </div>
            </Dialog.Popup>
          </Dialog.Viewport>
        </Dialog.Root>

        <AlertDialog.Root open={alertOpen} onOpenChange={setAlertOpen}>
          <AlertDialog.Trigger {...pillBtn}>Delete item</AlertDialog.Trigger>
          <AlertDialog.Viewport className="demo-dialog-viewport">
            <AlertDialog.Backdrop className="demo-dialog-backdrop" />
            <AlertDialog.Popup className="demo-dialog-popup">
              <AlertDialog.Title
                style={{ margin: 0, fontSize: 18, fontWeight: 600, color: 'var(--color12)' }}
              >
                Delete deployment?
              </AlertDialog.Title>
              <AlertDialog.Description
                style={{
                  margin: '8px 0 18px',
                  fontSize: 14.5,
                  lineHeight: '22px',
                  color: 'var(--color10)',
                }}
              >
                AlertDialog requires an explicit choice and maps to UIAlertController on iOS and
                Material AlertDialog on Android.
              </AlertDialog.Description>
              <div style={{ display: 'flex', justifyContent: 'flex-end', gap: 8 }}>
                <AlertDialog.Close {...pillBtn}>Keep</AlertDialog.Close>
                <Button
                  style={{
                    height: 34,
                    paddingInline: 14,
                    borderRadius: 999,
                    border: 0,
                    background: 'var(--red10)',
                    color: '#ffffff',
                    fontSize: 13.5,
                    fontWeight: 600,
                    cursor: 'pointer',
                  }}
                  onClick={() => {
                    setAlertOpen(false)
                    setStatus('Deleted via AlertDialog')
                  }}
                >
                  Delete
                </Button>
              </div>
            </AlertDialog.Popup>
          </AlertDialog.Viewport>
        </AlertDialog.Root>
      </div>

      <div style={{ fontSize: 13, color: 'var(--color10)' }}>
        {status}
      </div>
    </DemoShell>
  )
}

export function SheetDemo() {
  const [sheetOpen, setSheetOpen] = useState(false)
  const [status, setStatus] = useState('Click Open Sheet to preview a bottom sheet.')

  return (
    <DemoShell
      title="Bottom Sheet"
      note="Native detent sheet on iOS and Android; centered slide-up dialog on web"
    >
      <div style={{ display: 'flex', flexWrap: 'wrap', gap: 10 }}>
        <Sheet.Root open={sheetOpen} onOpenChange={setSheetOpen}>
          <Sheet.Trigger {...solidBtn}>Open Sheet</Sheet.Trigger>
          <Sheet.Viewport className="demo-sheet-viewport">
            <Sheet.Backdrop className="demo-dialog-backdrop" />
            <Sheet.Popup className="demo-sheet-popup">
              <div
                style={{
                  width: 36,
                  height: 4,
                  borderRadius: 999,
                  background: 'var(--color5)',
                  margin: '0 auto 14px',
                }}
              />
              <Sheet.Title
                style={{ margin: 0, fontSize: 18, fontWeight: 600, color: 'var(--color12)' }}
              >
                Quick share
              </Sheet.Title>
              <Sheet.Description
                style={{ margin: '6px 0 16px', fontSize: 14, color: 'var(--color10)' }}
              >
                Bottom sheets map to native detent sheets on iOS and Android and accessible slide-up
                dialogs on web.
              </Sheet.Description>
              <div style={{ display: 'flex', justifyContent: 'flex-end', gap: 8 }}>
                <Sheet.Close
                  {...solidBtn}
                  onClick={() => setStatus('Closed Sheet')}
                >
                  Done
                </Sheet.Close>
              </div>
            </Sheet.Popup>
          </Sheet.Viewport>
        </Sheet.Root>
      </div>

      <div style={{ fontSize: 13, color: 'var(--color10)' }}>
        {status}
      </div>
    </DemoShell>
  )
}

export function PopoverDemo() {
  return (
    <DemoShell
      title="Popover and Tooltip"
      note="Anchored Popover and hover/focus Tooltip in the native top layer"
    >
      <div style={{ display: 'flex', flexWrap: 'wrap', gap: 10 }}>
        <Popover.Root>
          <Popover.Trigger {...solidBtn}>Inspect Popover</Popover.Trigger>
          <Popover.Popup
            side="bottom"
            sideOffset={8}
            className="one-popup demo-popover-popup"
          >
            <Popover.Title
              style={{ margin: 0, fontSize: 14, fontWeight: 600, color: 'var(--color12)' }}
            >
              Anchored popover
            </Popover.Title>
            <Popover.Description
              style={{
                margin: '4px 0 10px',
                fontSize: 13,
                lineHeight: '19px',
                color: 'var(--color10)',
              }}
            >
              Uses native Popover API on web, UIPopoverPresentationController on iPad, and sheet
              fallback on compact iOS screens.
            </Popover.Description>
            <Popover.Close {...pillBtn}>Close</Popover.Close>
          </Popover.Popup>
        </Popover.Root>

        <Tooltip.Root delay={80} closeDelay={80}>
          <Tooltip.Trigger {...pillBtn}>Hover for Tooltip</Tooltip.Trigger>
          <Tooltip.Popup side="top" sideOffset={8} className="one-popup demo-tooltip-popup">
            Keyboard &amp; pointer accessible tooltip
          </Tooltip.Popup>
        </Tooltip.Root>
      </div>
    </DemoShell>
  )
}

export function MenusDemo() {
  const [sortBy, setSortBy] = useState('updated')
  const [showHidden, setShowHidden] = useState(false)
  const [lastAction, setLastAction] = useState('Open the menu or right-click the card below.')

  return (
    <DemoShell
      title="Native menus and context menus"
      note="Keyboard roving focus on web; UIMenu on iOS and NSMenu on macOS"
    >
      <div style={{ display: 'flex', flexWrap: 'wrap', gap: 12, alignItems: 'center' }}>
        <Menu.Root>
          <Menu.Trigger {...solidBtn}>Project actions ▾</Menu.Trigger>
          <Menu.Popup side="bottom" sideOffset={6} className="one-popup demo-menu-popup">
            <Menu.Item
              className="demo-menu-item"
              onClick={() => setLastAction('Triggered: Duplicate')}
            >
              Duplicate route
            </Menu.Item>
            <Menu.Item
              className="demo-menu-item"
              onClick={() => setLastAction('Triggered: Copy URL')}
            >
              Copy preview URL
            </Menu.Item>
            <Menu.Separator className="demo-menu-sep" />
            <Menu.CheckboxItem
              className="demo-menu-item"
              checked={showHidden}
              onCheckedChange={(checked) => {
                setShowHidden(checked)
                setLastAction(`Show dotfiles: ${checked ? 'on' : 'off'}`)
              }}
            >
              <span>{showHidden ? '✓ ' : '  '}Show hidden files</span>
            </Menu.CheckboxItem>
            <Menu.Separator className="demo-menu-sep" />
            <Menu.RadioGroup
              value={sortBy}
              onValueChange={(next) => {
                setSortBy(next)
                setLastAction(`Sorted by ${next}`)
              }}
            >
              <Menu.RadioItem value="updated" className="demo-menu-item">
                {sortBy === 'updated' ? '• ' : '  '}Sort by updated
              </Menu.RadioItem>
              <Menu.RadioItem value="name" className="demo-menu-item">
                {sortBy === 'name' ? '• ' : '  '}Sort by name
              </Menu.RadioItem>
            </Menu.RadioGroup>
            <Menu.Separator className="demo-menu-sep" />
            <Menu.Item
              className="demo-menu-item demo-menu-destructive"
              destructive
              onClick={() => setLastAction('Triggered: Archive project')}
            >
              Archive project
            </Menu.Item>
          </Menu.Popup>
        </Menu.Root>

        <span style={{ fontSize: 13, color: 'var(--color10)' }}>
          {lastAction}
        </span>
      </div>

      <ContextMenu.Root>
        <ContextMenu.Trigger
          style={{
            padding: '18px 20px',
            borderRadius: 12,
            border: '1px dashed var(--color5)',
            background: 'var(--color1)',
            color: 'var(--color11)',
            fontSize: 14,
            cursor: 'context-menu',
            userSelect: 'none',
          }}
        >
          Right-click (or long-press on iOS) anywhere inside this card to open a native ContextMenu.
        </ContextMenu.Trigger>
        <ContextMenu.Popup className="one-popup demo-menu-popup">
          <ContextMenu.Item
            className="demo-menu-item"
            onClick={() => setLastAction('Context: Inspect source')}
          >
            Inspect source
          </ContextMenu.Item>
          <ContextMenu.Item
            className="demo-menu-item"
            onClick={() => setLastAction('Context: Pin to top')}
          >
            Pin to top
          </ContextMenu.Item>
          <ContextMenu.Separator className="demo-menu-sep" />
          <ContextMenu.Item
            className="demo-menu-item demo-menu-destructive"
            destructive
            onClick={() => setLastAction('Context: Remove item')}
          >
            Remove
          </ContextMenu.Item>
        </ContextMenu.Popup>
      </ContextMenu.Root>
    </DemoShell>
  )
}

type LogRow = { id: number; route: string; platform: string; ms: number }

const PLATFORMS = ['Web', 'iOS', 'macOS', 'Android', 'Linux'] as const
const ROUTES = [
  '/index',
  '/docs/routing',
  '/ui',
  '/api/search',
  '/play/harbor',
  '/settings',
] as const

let cachedRows: LogRow[] | null = null
function getAllRows(): LogRow[] {
  if (!cachedRows) {
    cachedRows = Array.from({ length: 10_000 }, (_, i) => ({
      id: i + 1,
      route: ROUTES[i % ROUTES.length],
      platform: PLATFORMS[i % PLATFORMS.length],
      ms: 4 + ((i * 17) % 48),
    }))
  }
  return cachedRows
}

export function VirtualListDemo() {
  const listRef = useRef<import('one').VirtualListHandle>(null)
  const [query, setQuery] = useState('')
  const [platform, setPlatform] = useState<string>('All')

  const filtered = useMemo(() => {
    const q = query.trim().toLowerCase()
    const rows = getAllRows()
    if (platform === 'All' && !q) return rows
    return rows.filter((rowItem) => {
      if (platform !== 'All' && rowItem.platform !== platform) return false
      if (!q) return true
      return (
        rowItem.route.toLowerCase().includes(q) ||
        rowItem.platform.toLowerCase().includes(q) ||
        String(rowItem.id).includes(q)
      )
    })
  }, [query, platform])

  return (
    <DemoShell
      title="10,000-row VirtualList"
      note={`Rendering ${filtered.length.toLocaleString()} rows with constant DOM/native memory`}
      actions={
        <>
          <button
            type="button"
            {...pillBtn}
            onClick={() =>
              listRef.current?.scrollToIndex({
                index: Math.min(4999, filtered.length - 1),
                animated: true,
              })
            }
          >
            Jump to #5,000
          </button>
          <button
            type="button"
            {...pillBtn}
            onClick={() => listRef.current?.scrollToEnd({ animated: true })}
          >
            End
          </button>
        </>
      }
    >
      <div style={{ display: 'flex', gap: 10, flexWrap: 'wrap', alignItems: 'center' }}>
        <div style={{ flex: '1 1 200px' }}>
          <input
            {...fieldInput}
            value={query}
            onChange={(e) => setQuery(e.target.value)}
            placeholder="Filter by route, platform, or row #..."
            aria-label="Filter virtual list"
          />
        </div>
        <div style={{ display: 'inline-flex', gap: 4, flexWrap: 'wrap' }}>
          {['All', ...PLATFORMS].map((p) => {
            const active = platform === p
            return (
              <button
                key={p}
                type="button"
                onClick={() => setPlatform(p)}
                style={{
                  border: 0,
                  borderRadius: 999,
                  padding: '5px 11px',
                  fontSize: 12.5,
                  fontWeight: active ? 600 : 500,
                  cursor: 'pointer',
                  background: active ? 'var(--color12)' : 'var(--color3)',
                  color: active ? 'var(--color1)' : 'var(--color11)',
                }}
              >
                {p}
              </button>
            )
          })}
        </div>
      </div>

      <div
        style={{
          height: 280,
          borderRadius: 12,
          border: '1px solid var(--borderColor)',
          background: 'var(--color1)',
          overflow: 'hidden',
        }}
      >
        <VirtualList
          ref={listRef}
          items={filtered}
          itemKey={(item) => String(item.id)}
          estimatedRowHeight={42}
          style={{ height: 280 }}
          empty={
            <div style={{ padding: 24, textAlign: 'center', color: 'var(--color10)', fontSize: 14 }}>
              No rows match &quot;{query}&quot;
            </div>
          }
          renderItem={(item) => (
            <div
              style={{
                height: 42,
                padding: '0 14px',
                display: 'flex',
                alignItems: 'center',
                justifyContent: 'space-between',
                borderBottom: '1px solid var(--borderColor)',
                fontSize: 13.5,
                fontVariantNumeric: 'tabular-nums',
              }}
            >
              <div style={{ display: 'flex', alignItems: 'center', gap: 12 }}>
                <span
                  style={{
                    fontFamily: 'var(--font-mono)',
                    fontSize: 12,
                    color: 'var(--color9)',
                    minWidth: 54,
                  }}
                >
                  #{item.id}
                </span>
                <span style={{ fontFamily: 'var(--font-mono)', color: 'var(--color12)' }}>
                  {item.route}
                </span>
              </div>
              <div style={{ display: 'flex', alignItems: 'center', gap: 12 }}>
                <span style={{ fontSize: 12.5, color: 'var(--color10)' }}>{item.platform}</span>
                <span
                  style={{
                    fontFamily: 'var(--font-mono)',
                    fontSize: 12.5,
                    color: 'var(--green11)',
                    minWidth: 44,
                    textAlign: 'right',
                  }}
                >
                  {item.ms} ms
                </span>
              </div>
            </div>
          )}
        />
      </div>
    </DemoShell>
  )
}

export function TabsDisclosureDemo() {
  const [bannerVisible, setBannerVisible] = useState(true)
  const [progress, setProgress] = useState(64)

  return (
    <DemoShell
      title="Tabs, Accordion, Presence, and Progress"
      note="Interactive One.UI.Tabs, Accordion, Presence, Progress, and Spinner"
    >
      <Tabs.Root defaultValue="web">
        <Tabs.List
          style={{
            display: 'inline-flex',
            gap: 2,
            padding: 3,
            borderRadius: 999,
            background: 'var(--color3)',
            marginBottom: 12,
          }}
        >
          {[
            { value: 'web', label: 'Web DOM' },
            { value: 'ios', label: 'iOS UIKit' },
            { value: 'desktop', label: 'macOS & Linux' },
          ].map((tab) => (
            <Tabs.Tab key={tab.value} value={tab.value} className="demo-tab-item">
              {tab.label}
            </Tabs.Tab>
          ))}
        </Tabs.List>

        <Tabs.Panel value="web" className="demo-tab-panel">
          Renders semantic HTML and WAI-ARIA tab roles directly to the browser DOM with roving
          arrow-key focus.
        </Tabs.Panel>
        <Tabs.Panel value="ios" className="demo-tab-panel">
          Maps directly to UISegmentedControl on iOS with native Liquid Glass chrome and haptic
          feedback.
        </Tabs.Panel>
        <Tabs.Panel value="desktop" className="demo-tab-panel">
          Maps to native AppKit segmented controls on macOS and GTK controls on Linux from the same
          JSX.
        </Tabs.Panel>
      </Tabs.Root>

      <Accordion.Root
        defaultValue={['item-1']}
        style={{
          border: '1px solid var(--borderColor)',
          borderRadius: 12,
          background: 'var(--color1)',
          overflow: 'hidden',
        }}
      >
        {[
          {
            value: 'item-1',
            title: 'Does One.UI ship zero third-party runtime dependencies?',
            body: 'Yes. Every One.UI primitive ships directly inside the one package and compiles straight to DOM or native platform controls.',
          },
          {
            value: 'item-2',
            title: 'How does Presence handle exit animations?',
            body: 'Presence keeps leaving keyed children mounted with hidden until their CSS transition finishes, reversing smoothly if they return.',
          },
        ].map((entry, idx) => (
          <Accordion.Item
            key={entry.value}
            value={entry.value}
            style={{ borderTop: idx > 0 ? '1px solid var(--borderColor)' : undefined }}
          >
            <Accordion.Header style={{ margin: 0 }}>
              <Accordion.Trigger className="demo-acc-trigger">
                <span>{entry.title}</span>
                <span className="demo-acc-plus">+</span>
              </Accordion.Trigger>
            </Accordion.Header>
            <Accordion.Panel className="demo-acc-panel">
              {entry.body}
            </Accordion.Panel>
          </Accordion.Item>
        ))}
      </Accordion.Root>

      <div
        style={{
          display: 'grid',
          gridTemplateColumns: 'repeat(auto-fit, minmax(220px, 1fr))',
          gap: 16,
          alignItems: 'center',
        }}
      >
        <div style={{ display: 'flex', flexDirection: 'column', gap: 8 }}>
          <div style={{ display: 'flex', alignItems: 'center', justifyContent: 'space-between' }}>
            <span style={{ fontSize: 13.5, fontWeight: 500, color: 'var(--color12)' }}>
              Presence exit transition
            </span>
            <button type="button" {...pillBtn} onClick={() => setBannerVisible((v) => !v)}>
              {bannerVisible ? 'Hide' : 'Show'}
            </button>
          </div>
          <div style={{ minHeight: 44 }}>
            <Presence>
              {bannerVisible && (
                <div key="saved-banner" className="demo-presence-card">
                  Changes synced to local SQLite.
                </div>
              )}
            </Presence>
          </div>
        </div>

        <div style={{ display: 'flex', flexDirection: 'column', gap: 10 }}>
          <div
            style={{
              display: 'flex',
              alignItems: 'center',
              justifyContent: 'space-between',
              gap: 8,
            }}
          >
            <span style={{ fontSize: 13.5, fontWeight: 500, color: 'var(--color12)' }}>
              Build progress ({progress}%)
            </span>
            <div style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <Spinner style={{ width: 16, height: 16, color: 'var(--color10)' }} />
              <button
                type="button"
                {...pillBtn}
                onClick={() => setProgress((p) => (p >= 100 ? 20 : Math.min(100, p + 20)))}
              >
                Step +20%
              </button>
            </div>
          </div>
          <Progress.Root value={progress} max={100}>
            <Progress.Track
              style={{
                width: '100%',
                height: 6,
                borderRadius: 999,
                background: 'var(--color4)',
                overflow: 'hidden',
              }}
            >
              <Progress.Indicator
                style={{
                  height: '100%',
                  borderRadius: 999,
                  background: 'var(--color12)',
                  transition: 'width 200ms ease',
                }}
              />
            </Progress.Track>
          </Progress.Root>
        </div>
      </div>
    </DemoShell>
  )
}
