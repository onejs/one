import { useEffect, useState } from 'react'
import { COPY_EDIT_KEY } from './key'

// temporary, preview only: open the site with ?edit, then tap any text to rewrite it.
// editing stays on for that tab only. each change is kept on this device, re-applied on
// every page while editing, and posted to /api/copy-edits for the docs lead to apply to
// the source. remove before launch.

type Edit = {
  id: string
  path: string
  before: string
  after: string
  context: string
  whole: boolean
  sent?: boolean
}

const EDITS_STORE = 'one-copy-edits'
const ON_STORE = 'one-copy-edit-on'
const TAB_STORE = 'one-copy-edit-tab'
const UI = '[data-copy-edit-ui]'
const BLOCK = 'p,h1,h2,h3,h4,h5,h6,li,td,th,dt,dd,figcaption,blockquote,summary,label,a,button'

function isEdit(value: unknown): value is Edit {
  return (
    typeof value === 'object' &&
    value !== null &&
    'id' in value &&
    typeof value.id === 'string' &&
    'path' in value &&
    typeof value.path === 'string' &&
    'before' in value &&
    typeof value.before === 'string' &&
    'after' in value &&
    typeof value.after === 'string'
  )
}

function parseEdits(text: string | null): Edit[] {
  try {
    const value: unknown = JSON.parse(text ?? '[]')
    return Array.isArray(value) ? value.filter(isEdit) : []
  } catch {
    return []
  }
}

const readEdits = () => parseEdits(localStorage.getItem(EDITS_STORE))
const writeEdits = (edits: Edit[]) =>
  localStorage.setItem(EDITS_STORE, JSON.stringify(edits))

function textNodes(root: Node) {
  const walker = document.createTreeWalker(root, NodeFilter.SHOW_TEXT)
  const nodes: Text[] = []
  for (let node = walker.nextNode(); node; node = walker.nextNode()) {
    const parent = node.parentElement
    if (node instanceof Text && parent && !parent.closest(`script,style,noscript,${UI}`))
      nodes.push(node)
  }
  return nodes
}

const blockOf = (element: Element) => element.closest(BLOCK) ?? element
const innerText = (element: Element) =>
  element instanceof HTMLElement ? element.innerText : (element.textContent ?? '')

function applyEdits(applied: Set<string>) {
  const path = location.pathname
  const pending = readEdits().filter((edit) => edit.path === path && !applied.has(edit.id))
  if (!pending.length) return
  for (const edit of pending) {
    const nodes = textNodes(document.body)
    if (edit.whole) {
      for (const node of nodes) {
        let element = node.parentElement
        for (let depth = 0; element && depth < 4; depth++, element = element.parentElement) {
          if (innerText(element) !== edit.before) continue
          // keep line breaks and inline markup when each line still has its own text node
          const parts = textNodes(element)
          const lines = edit.after.split('\n').filter((line) => line.trim())
          if (parts.length === lines.length)
            parts.forEach((part, index) => (part.data = lines[index] ?? ''))
          else element.textContent = edit.after
          applied.add(edit.id)
          break
        }
        if (applied.has(edit.id)) break
      }
      continue
    }
    const matches = nodes.filter((node) => node.data === edit.before)
    const match =
      matches.find(
        (node) => node.parentElement && innerText(blockOf(node.parentElement)) === edit.context,
      ) ?? matches[0]
    if (!match) continue
    match.data = edit.after
    applied.add(edit.id)
  }
}

export function CopyEdit() {
  const [key, setKey] = useState<string>()
  const [on, setOn] = useState(true)
  const [count, setCount] = useState(0)
  const [unsent, setUnsent] = useState(0)

  useEffect(() => {
    const url = new URL(location.href)
    if (url.searchParams.has('edit')) {
      sessionStorage.setItem(TAB_STORE, 'on')
      url.searchParams.delete('edit')
      history.replaceState(history.state, '', url)
    }
    if (sessionStorage.getItem(TAB_STORE) !== 'on') return
    setKey(COPY_EDIT_KEY)
    setOn(localStorage.getItem(ON_STORE) !== 'off')
  }, [])

  // show saved rewrites on every page, including ones made on another device
  useEffect(() => {
    if (!key) return
    const applied = new Set<string>()
    let path = location.pathname
    const timers = new Set<ReturnType<typeof setTimeout>>()
    const refresh = () => {
      const edits = readEdits()
      setCount(edits.length)
      setUnsent(edits.filter((edit) => !edit.sent).length)
    }
    const applySoon = () => {
      // after hydration: changing text React has not adopted yet makes it re-render the page
      for (const delay of [800, 2500])
        timers.add(setTimeout(() => applyEdits(applied), delay))
    }
    const send = async (edit: Edit) => {
      const response = await fetch('/api/copy-edits', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ ...edit, key }),
      }).catch(() => undefined)
      if (!response?.ok) return
      writeEdits(readEdits().map((saved) => (saved.id === edit.id ? { ...saved, sent: true } : saved)))
      refresh()
    }
    const sync = async () => {
      const response = await fetch('/api/copy-edits?key=' + encodeURIComponent(key)).catch(
        () => undefined,
      )
      if (response?.ok) {
        const remote = parseEdits(await response.text())
        // an edit the lead removed (applied to the source, or undone) goes away here too;
        // the store lists a new edit up to a minute late, so recent ones are kept
        const listed = new Set(remote.map((edit) => edit.id))
        const local = readEdits().filter(
          (edit) =>
            !edit.sent ||
            listed.has(edit.id) ||
            Date.now() - parseInt(edit.id, 36) < 120_000,
        )
        const known = new Set(local.map((edit) => edit.id))
        writeEdits(
          [...local, ...remote.filter((edit) => !known.has(edit.id)).map((edit) => ({ ...edit, sent: true }))].sort(
            (a, b) => a.id.localeCompare(b.id),
          ),
        )
      }
      refresh()
      applySoon()
      for (const edit of readEdits()) if (!edit.sent) void send(edit)
    }
    void sync()
    const watch = setInterval(() => {
      if (location.pathname === path) return
      path = location.pathname
      applied.clear()
      applySoon()
    }, 400)

    if (!on) {
      return () => {
        clearInterval(watch)
        for (const timer of timers) clearTimeout(timer)
      }
    }

    let editing:
      | { element: HTMLElement; nodes: Text[]; before: string[]; context: string; whole: string }
      | undefined

    const finish = () => {
      if (!editing) return
      const { element, nodes, before, context, whole } = editing
      editing = undefined
      element.removeAttribute('data-copy-editing')
      element.removeEventListener('keydown', onKey)
      const now = textNodes(element)
      const stable = now.length === nodes.length && now.every((node, index) => node === nodes[index])
      const made: Edit[] = []
      const record = (from: string, to: string, isWhole: boolean) =>
        made.push({
          id: `${Date.now().toString(36)}-${made.length}${Math.random().toString(36).slice(2, 9)}`,
          path: location.pathname,
          before: from,
          after: to,
          context,
          whole: isWhole,
        })
      if (stable) {
        nodes.forEach((node, index) => {
          const from = before[index]
          if (from !== undefined && node.data !== from) record(from, node.data, false)
        })
      } else if (innerText(element) !== whole) record(whole, innerText(element), true)
      if (!made.length) return
      writeEdits([...readEdits(), ...made])
      for (const edit of made) applied.add(edit.id)
      refresh()
      for (const edit of made) void send(edit)
    }

    const onKey = (event: KeyboardEvent) => {
      if (!editing) return
      if (event.key === 'Enter' && !event.shiftKey) {
        event.preventDefault()
        editing.element.blur()
      } else if (event.key === 'Escape') {
        const { nodes, before } = editing
        nodes.forEach((node, index) => {
          const from = before[index]
          if (from !== undefined && node.isConnected) node.data = from
        })
        editing.element.blur()
      }
    }

    // every text element is editable while edit mode is on, so a tap focuses it and opens
    // the keyboard natively; ios safari does not deliver taps on plain text to the document
    const TARGET = 'data-copy-edit-target'
    const mark = () => {
      for (const node of textNodes(document.body)) {
        const element = node.parentElement
        if (!(element instanceof HTMLElement) || element.hasAttribute(TARGET)) continue
        element.setAttribute(TARGET, '')
        element.setAttribute('contenteditable', 'plaintext-only')
        if (element.contentEditable !== 'plaintext-only') element.contentEditable = 'true'
      }
    }

    const onFocus = (event: FocusEvent) => {
      const element = event.target
      if (!(element instanceof HTMLElement) || !element.hasAttribute(TARGET)) return
      if (editing?.element === element) return
      finish()
      const nodes = textNodes(element)
      editing = {
        element,
        nodes,
        before: nodes.map((item) => item.data),
        context: innerText(blockOf(element)),
        whole: innerText(element),
      }
      element.setAttribute('data-copy-editing', '')
      element.addEventListener('keydown', onKey)
      element.addEventListener('blur', finish, { once: true })
    }

    // a tap on an editable link or button edits its text instead of following it
    const onClick = (event: MouseEvent) => {
      const target = event.target
      if (!(target instanceof Element) || target.closest(UI)) return
      if (target.closest(`[${TARGET}]`) && target.closest('a,button,summary,label')) {
        event.preventDefault()
        event.stopPropagation()
      }
    }

    mark()
    const marking = setInterval(mark, 500)
    document.addEventListener('focusin', onFocus)
    document.addEventListener('click', onClick, true)
    return () => {
      finish()
      clearInterval(marking)
      document.removeEventListener('focusin', onFocus)
      document.removeEventListener('click', onClick, true)
      for (const element of document.querySelectorAll(`[${TARGET}]`)) {
        element.removeAttribute(TARGET)
        element.removeAttribute('contenteditable')
      }
      clearInterval(watch)
      for (const timer of timers) clearTimeout(timer)
    }
  }, [key, on])

  if (!key) return null

  const toggle = () => {
    localStorage.setItem(ON_STORE, on ? 'off' : 'on')
    setOn(!on)
  }
  const copy = () =>
    navigator.clipboard.writeText(
      readEdits()
        .map((edit) => `${edit.path}\n- ${edit.before}\n+ ${edit.after}`)
        .join('\n\n'),
    )
  const button = {
    font: 'inherit',
    color: '#111',
    background: '#fff',
    border: 0,
    borderRadius: 999,
    padding: '4px 12px',
    cursor: 'pointer',
  }

  return (
    <div
      data-copy-edit-ui=""
      style={{
        position: 'fixed',
        left: '50%',
        bottom: 'calc(12px + env(safe-area-inset-bottom, 0px))',
        transform: 'translateX(-50%)',
        zIndex: 2147483647,
        display: 'flex',
        gap: 8,
        alignItems: 'center',
        whiteSpace: 'nowrap',
        padding: '6px 6px 6px 14px',
        borderRadius: 999,
        background: '#111',
        color: '#fff',
        font: '500 13px/20px system-ui',
        boxShadow: '0 4px 16px rgba(0, 0, 0, 0.3)',
      }}
    >
      <style
        dangerouslySetInnerHTML={{
          __html:
            '[data-copy-editing]{outline:2px solid #2f7cf6;outline-offset:3px;border-radius:2px;cursor:text}',
        }}
      />
      <span>
        {on ? 'Tap text to rewrite' : 'Rewriting off'}
        {count ? ` · ${count} saved` : ''}
      </span>
      {unsent ? (
        <button type="button" style={button} onClick={copy}>
          Copy {unsent} unsent
        </button>
      ) : null}
      <button type="button" style={button} onClick={toggle}>
        {on ? 'Done' : 'Rewrite'}
      </button>
    </div>
  )
}
