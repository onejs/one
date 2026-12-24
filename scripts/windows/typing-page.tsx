import { useState } from 'react'

export default function Home() {
  const [text, setText] = useState('')
  return (
    <main style={{ padding: 24 }}>
      <h1>Typing</h1>
      <input
        aria-label="Controlled"
        value={text}
        onChange={(event) => setText(event.currentTarget.value)}
        style={{ width: 800, height: 40 }}
      />
      <p>
        <input aria-label="Uncontrolled" style={{ width: 800, height: 40 }} />
      </p>
    </main>
  )
}
