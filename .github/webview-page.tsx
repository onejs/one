import { useEffect, useRef, useState } from 'react'
import { WebView } from 'one/ui'
import Probe from '../components/Probe'

const page = (color: string) => ({ html: `<body style='margin:0;background:${color}'></body>` })

export default function Index() {
  const probe = useRef<{ paint(color: string): Promise<void> }>(null)
  const [width, setWidth] = useState(0)
  useEffect(() => {
    if (width) void probe.current?.paint('#0000ff')
  }, [width])
  return (
    <main style={{ paddingTop: 20 }}>
      <div style={{ display: 'flex', flexDirection: 'column' }}>
        <WebView source={page('#f0f')} style={{ width: 320, height: 60 }} />
      </div>
      <div style={{ background: '#ffff00', height: 20 }} />
      <div>
        <WebView source={page('#0ff')} style={{ width: 320, height: 60 }} />
      </div>
      <div style={{ background: '#ffff00', height: 20 }} />
      <WebView source={page('#f80')} style={{ width: 320, height: 60, display: 'block' }} />
      <div style={{ background: '#ffff00', height: 20 }} />
      <div style={{ display: 'flex', flexDirection: 'column' }}>
        <Probe ref={probe} label={width ? `width ${width}` : 'waiting'} onReady={async (next) => setWidth(next)} dom={{ style: { height: 100 } }} />
      </div>
      {width > 0 && <div style={{ background: '#00ff00', height: 40 }} />}
    </main>
  )
}
