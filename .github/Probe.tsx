'use dom'
import { useEffect, useState, type Ref } from 'react'
import { useDOMImperativeHandle, type DOMProps } from 'one/dom'

export default function Probe({
  label,
  onReady,
  ref,
}: {
  label: string
  onReady: (width: number) => Promise<void>
  dom?: DOMProps
  ref?: Ref<{ paint(color: string): Promise<void> }>
}) {
  const [color, setColor] = useState('#ff0000')
  useDOMImperativeHandle(ref, () => ({ paint: async (next: string) => setColor(next) }), [])
  useEffect(() => {
    void onReady(window.innerWidth)
  }, [])
  return (
    <div style={{ background: color, height: 160, color: 'white', font: '24px system-ui' }}>
      {label}
    </div>
  )
}
