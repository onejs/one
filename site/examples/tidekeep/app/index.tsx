import { useRouter } from 'one'
import { useState } from 'react'
import keyArt from '../assets/key-art.webp'
import { VoyageControls } from '../components/VoyageControls'
import { levels } from '../game/levels'

export default function Title() {
  const router = useRouter()
  const [level, setLevel] = useState<(typeof levels)[number]>(levels[0])
  return (
    <main
      style={{
        position: 'absolute',
        inset: 0,
        backgroundColor: '#1c2350',
        fontFamily: 'system-ui',
      }}
    >
      <img
        src={keyArt}
        alt=""
        style={{
          position: 'absolute',
          inset: 0,
          width: '100%',
          height: '100%',
          objectFit: 'cover',
        }}
      />
      <header
        style={{
          position: 'absolute',
          top: 96,
          left: 0,
          right: 0,
          display: 'flex',
          flexDirection: 'column',
          alignItems: 'center',
          color: '#fff8e8',
          textShadow: '0 2px 12px rgba(20, 20, 60, 0.6)',
        }}
      >
        <h1 style={{ margin: 0, fontSize: 56, fontWeight: '800', letterSpacing: -1 }}>
          Tidekeep
        </h1>
        <p style={{ margin: 0, fontSize: 17, fontWeight: '600', opacity: 0.9 }}>
          Keep the light. Outlast the tide.
        </p>
      </header>
      <footer
        style={{
          position: 'absolute',
          bottom: 64,
          left: 0,
          right: 0,
          display: 'flex',
          flexDirection: 'column',
          alignItems: 'center',
          gap: 14,
        }}
      >
        <VoyageControls
          levels={levels}
          level={level}
          onSelect={(id) => setLevel(levels.find((item) => item.id === id) ?? levels[0])}
          onStart={() => router.push(`/play/${level.id}`)}
        />
      </footer>
    </main>
  )
}
