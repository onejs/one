import { useEffect, useRef, useState } from 'react'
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
    </main>
  )
}
