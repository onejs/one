import { useState } from 'react'

export default function Home() {
  const [count, setCount] = useState(0)
  return (
    <main style={{ display: 'flex', flexDirection: 'column', padding: 24, gap: 12 }}>
      <h1>My One Stage</h1>
      <button onClick={() => setCount(count + 1)}>Count {count}</button>
    </main>
  )
}
