import { useSyncExternalStore } from 'react'
import { snapshot, subscribe } from '../setup'

export default function Home() {
  const count = useSyncExternalStore(subscribe, snapshot, snapshot)
  return (
    <div style={{ paddingTop: 96, textAlign: 'center', fontSize: 28, color: '#183153' }}>
      {count ? `Destination ${count}` : 'Home'}
    </div>
  )
}
