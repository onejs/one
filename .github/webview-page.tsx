import { WebView } from 'one/ui'
import { useState } from 'react'

export default function Home() {
  const [loads, setLoads] = useState(0)
  const [message, setMessage] = useState('')
  return (
    <main style={{ padding: 24, display: 'flex', flexDirection: 'column', gap: 12 }}>
      <iframe title="Red frame" srcDoc="<body style='margin:0;background:#f00'></body>" onLoad={() => setLoads((n) => n + 1)} style={{ width: 300, height: 150, border: 0 }} />
      <WebView source={{ html: "<body style='margin:0;background:#00f'></body>" }} script="window.oneWebView.postMessage('hello')" onMessage={setMessage} style={{ width: 300, height: 150 }} />
      <div style={{ width: 300, height: 60, background: loads > 0 ? '#0f0' : '#888' }} />
      <div style={{ width: 300, height: 60, background: message === 'hello' ? '#ff0' : '#888' }} />
    </main>
  )
}
