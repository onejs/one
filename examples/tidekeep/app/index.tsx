import '../components/tidekeep.css'
import { One, useRouter } from 'one'
import { Scene } from 'one/game'
import { useEffect, useLayoutEffect, useState } from 'react'
import { VoyageControls } from '../components/VoyageControls'
import { levels } from '../game/levels'
import { applySound, useSettings } from '../game/settings'
import { createTidekeep } from '../game/tidekeep'

export default function Title() {
  const router = useRouter()
  const [level, setLevel] = useState<(typeof levels)[number]>(levels[0])
  const [{ world, camera }] = useState(() =>
    createTidekeep({ level: 1, seed: 7, showcase: true }),
  )
  const [ready, setReady] = useState(false)
  const options = useSettings()
  useEffect(() => applySound(world), [world, options.sound])
  useLayoutEffect(() => {
    if (One.platform === 'ios') One.LaunchScreen.preventAutoHide()
  }, [])
  useEffect(() => {
    if (!ready || One.platform !== 'ios') return
    One.LaunchScreen.hide({ fade: true })
  }, [ready])
  useEffect(
    () => () => {
      if (One.platform === 'ios') One.LaunchScreen.hide({ fade: true })
    },
    [],
  )
  return (
    <main className="screen">
      <Scene.View
        world={world}
        cameras={camera}
        quality={Scene.quality[options.graphics]}
        style={{ position: 'absolute', inset: 0, width: '100%', height: '100%' }}
        onReady={() => setReady(true)}
      />
      <div className={ready ? 'cover cover-gone' : 'cover'} />
      <header className="title">
        <h1 className="wordmark">Tidekeep</h1>
        <p className="tagline">Keep the light through twelve nights</p>
      </header>
      <footer className="voyage">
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
