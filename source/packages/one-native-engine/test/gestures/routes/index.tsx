import { useRef, useState } from 'react'

export default function GestureList() {
  const start = useRef(0)
  const [held, setHeld] = useState(false)
  const [opened, setOpened] = useState(false)
  const [presses, setPresses] = useState(0)
  const [scrolled, setScrolled] = useState(false)
  if (opened) return <h1 style={{ marginTop: 120 }}>Profile settings</h1>
  return (
    <main
      onScroll={() => setScrolled(true)}
      style={{ height: '100vh', overflowY: 'scroll' }}
    >
      <div style={{ height: '20vh', flexShrink: 0 }} />
      <button
        style={{ height: '10vh', width: '100%', flexShrink: 0 }}
        onPointerDown={() => {
          start.current = Date.now()
        }}
        onPointerUp={() => setHeld(Date.now() - start.current >= 400)}
        onClick={() => setPresses((count) => count + 1)}
      >
        {held ? 'Held' : `Presses ${presses}`}
      </button>
      {Array.from({ length: 8 }, (_, index) => (
        <div key={index} style={{ height: '10vh', flexShrink: 0 }}>
          Item {index}
        </div>
      ))}
      <button
        style={{ height: 64, width: '100%', flexShrink: 0 }}
        onClick={() => setOpened(scrolled)}
      >
        Open profile
      </button>
      <div style={{ height: 120, flexShrink: 0 }} />
    </main>
  )
}
