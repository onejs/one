import { Windows } from 'one/desktop'
import { useEffect, useState } from 'react'

export default function Home() {
  const [open, setOpen] = useState(false)
  const [text, setText] = useState('')
  const [notes, setNotes] = useState('')
  const [focuses, setFocuses] = useState(0)
  const [tabs, setTabs] = useState(0)
  const [keys, setKeys] = useState('')
  const [scrolled, setScrolled] = useState(0)
  const [gone, setGone] = useState(false)
  const [blurs, setBlurs] = useState(0)
  useEffect(() => {
    const down = (event: KeyboardEvent) => setKeys((all) => (all + event.key).slice(-24))
    window.addEventListener('keydown', down)
    return () => window.removeEventListener('keydown', down)
  }, [])
  if (open) return <Second back={() => setOpen(false)} />
  return (
    <main style={{ padding: 24 }} onKeyDown={(event) => event.key === 'Tab' && setTabs((n) => n + 1)}>
      <h1>Race page</h1>
      <input aria-label="Message" value={text} onChange={(event) => setText(event.currentTarget.value)}
        onFocus={() => setFocuses((n) => n + 1)} onBlur={() => setBlurs((n) => n + 1)} style={{ width: 320, height: 40, fontSize: 17 }} />
      <p><button style={{ height: 40 }}>Drawn button</button></p>
      <textarea aria-label="Notes" value={notes} onChange={(event) => setNotes(event.currentTarget.value)}
        style={{ width: 320, height: 64, fontSize: 14 }} />
      <p>{`Focused ${focuses}`}</p>
      <p>{`Tabs ${tabs}`}</p>
      <p>{`Blurs ${blurs}`}</p>
      <p>{`Keys ${keys}`}</p>
      <Windows.Button label="Open" onPress={() => setOpen(true)} style={{ width: 140, height: 40 }} />
      <p>{`Entered ${text}`}</p>
      <p>{`Scrolled ${scrolled}`}</p>
      <div onScroll={(event) => setScrolled(Math.round(event.currentTarget.scrollTop))}
        style={{ position: 'absolute', left: 420, top: 40, width: 200, height: 300, overflowY: 'auto', border: '1px solid #888' }}>
        {Array.from({ length: 200 }, (_, row) => <div key={row} style={{ height: 32 }}>{`Row ${row}`}</div>)}
      </div>
      {!gone && <Windows.Button label="Gone" onPress={() => setGone(true)} style={{ width: 140, height: 40 }} />}
    </main>
  )
}

function Second({ back }: { back(): void }) {
  const [presses, setPresses] = useState(0)
  return (
    <main style={{ padding: 24 }}>
      <h1>Second page</h1>
      <div style={{ display: 'flex', gap: 10 }}>
        <Windows.Button label="Read" onPress={() => setPresses((n) => n + 1)} style={{ width: 140, height: 40 }} />
        <Windows.Button label="Back" onPress={back} style={{ width: 140, height: 40 }} />
        <Windows.Menu label="Actions" items={['One', 'Two']} onSelect={() => {}} style={{ width: 140, height: 40 }} />
      </div>
      <p>{`Pressed ${presses}`}</p>
    </main>
  )
}
