import { Markdown } from 'one/markdown'
import { useEffect, useState } from 'react'

export default function Home() {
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
