import { useEffect, useLayoutEffect, useRef, useState } from 'react'
import { WebView } from 'one/ui'
import Probe from '../components/Probe'

export default function Index() {
  const probe = useRef<{ paint(color: string): Promise<void> }>(null)
  const [width, setWidth] = useState(0)
  useEffect(() => {
    if (width) void probe.current?.paint('#0000ff')
  }, [width])
  return (
    <main style={{ paddingTop: 80 }}>
      <Probe
        ref={probe}
        label={width ? `width ${width}` : 'waiting'}
        onReady={async (next) => setWidth(next)}
        dom={{ style: { height: 160 } }}
      />
      {width > 0 && <div style={{ background: '#00ff00', height: 120 }} />}
      <Probe label="fixed" onReady={async () => {}} dom={{ style: { height: 100, width: 320 } }} />
      <div style={{ background: '#ffff00', height: 40 }} />
      <WebView source={{ html: "<body style='margin:0;background:#f0f'></body>" }} style={{ width: 320, height: 80 }} />
      <Later />
    </main>
  )
}

function Later() {
  const [ready, setReady] = useState(false)
  useLayoutEffect(() => setReady(true), [])
  if (!ready) return null
  return <WebView source={{ html: "<body style='margin:0;background:#0ff'></body>" }} style={{ width: 320, height: 80 }} />
}
