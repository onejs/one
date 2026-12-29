import { One } from 'one'
import { Windows } from 'one/desktop'
import { Markdown } from 'one/markdown'
import {
  Clipboard,
  StandardDataFormats,
  type DataPackageView,
} from 'one/windows/Windows.ApplicationModel.DataTransfer'
import { FileOpenPicker } from 'one/windows/Windows.Storage.Pickers'
import { useEffect, useState, useRef } from 'react'
import type { StorageFile } from 'one/windows/Windows.Storage'

export default function Home() {
  const [notesPage, setNotesPage] = useState(false)
  const [text, setText] = useState('')
  const [notes, setNotes] = useState('')
  const [scrolled, setScrolled] = useState(0)
  const [width, setWidth] = useState(0)
  const [focuses, setFocuses] = useState(0)
  useEffect(() => {
    const measure = () => setWidth(window.innerWidth)
    measure()
    window.addEventListener('resize', measure)
    return () => window.removeEventListener('resize', measure)
  }, [])
  if (notesPage) return <Notes />
  return (
    <main style={{ padding: 24, fontFamily: 'system-ui' }}>
      <h1>Installed One app</h1>
      <div style={{ position: 'absolute', top: 16, right: 24, width: 200, fontSize: 16 }}>
        <Markdown source={'Before the list\n\n- Indented item'} />
      </div>
      <p>{`Window ${width} wide`}</p>
      <input
        aria-label="Message"
        value={text}
        onChange={(event) => setText(event.currentTarget.value)}
        onFocus={() => setFocuses((count) => count + 1)}
        style={{ width: 320, height: 40, fontSize: 17 }}
      />
      <textarea
        aria-label="Notes"
        value={notes}
        onChange={(event) => setNotes(event.currentTarget.value)}
        style={{ width: 320, height: 64, marginLeft: 16, fontSize: 14 }}
      />
      <p>{`Entered ${text}`}</p>
      <p>{`Notes ${JSON.stringify(notes)}`}</p>
      <p>{`Scrolled ${scrolled}`}</p>
      <Windows.Button
        label="Open notes"
        onPress={() => setNotesPage(true)}
        style={{ position: 'absolute', right: 24, top: 196, width: 130, height: 36 }}
      />
      <p>{`Focused ${focuses}`}</p>
      <div
        aria-label="Rows"
        onScroll={(event) => setScrolled(Math.round(event.currentTarget.scrollTop))}
        style={{ height: 240, overflowY: 'auto', border: '1px solid #888' }}
      >
        {Array.from({ length: 200 }, (_, row) => (
          <div key={row} style={{ height: 32, lineHeight: '32px', paddingLeft: 12 }}>
            {`Row ${row}`}
          </div>
        ))}
      </div>
    </main>
  )
}

const savedNote = 'notes.saved'
const control = { width: 140, height: 40 }

function Notes() {
  const held = useRef<{
    clipboard?: DataPackageView
    picker?: FileOpenPicker
    file?: StorageFile | null
  }>({})
  const [text, setText] = useState('')
  const [path, setPath] = useState('')
  const [status, setStatus] = useState('Ready')
  async function paste() {
    try {
      setStatus('Reading clipboard')
      const item = (held.current.clipboard = Clipboard.getContent())
      if (!item.contains(StandardDataFormats.text)) return setStatus('No clipboard text')
      setText(await item.getTextAsync())
      setStatus('Pasted')
    } catch (error) {
      setStatus(String(error))
    }
  }
  async function choose() {
    try {
      setStatus('Choosing a note')
      const picker = (held.current.picker = new FileOpenPicker())
      picker.fileTypeFilter.append('.md')
      const file = (held.current.file = await picker.pickSingleFileAsync())
      if (!file) return setStatus('Canceled')
      setPath(file.path)
      const url = new URL('file:///')
      url.pathname = file.path.replaceAll('\\', '/')
      const response = await fetch(url.href)
      if (!response.ok) throw Error('Read failed ' + response.status)
      setText(await response.text())
      setStatus('Opened ' + file.name)
    } catch (error) {
      setStatus(String(error))
    }
  }
  function select(which: number) {
    if (which === 0) {
      One.Storage.setItem(savedNote, text)
      setStatus('Saved copy')
    } else {
      setText(One.Storage.getItem(savedNote) ?? '')
      setStatus('Reopened copy')
    }
  }
  return (
    <main style={{ padding: 24 }}>
      <h1>Field Notes</h1>
      <div style={{ display: 'flex', gap: 10 }}>
        <Windows.Button label="Read clipboard" style={control} onPress={paste} />
        <Windows.Button label="Choose note" style={control} onPress={choose} />
        <Windows.Menu
          label="Note actions"
          style={control}
          items={['Save a copy', 'Reopen copy']}
          onSelect={select}
        />
      </div>
      <p>{status}</p>
      <p>{path}</p>
      <textarea
        aria-label="Memo"
        value={text}
        onChange={(event) => setText(event.currentTarget.value)}
        style={{
          width: 520,
          height: 130,
          fontFamily: 'Consolas',
          fontWeight: 700,
          letterSpacing: 2,
          fontSize: 19,
        }}
      />
      <section style={{ padding: 12 }}>
        <Markdown source={text || 'No note yet'} />
      </section>
    </main>
  )
}
