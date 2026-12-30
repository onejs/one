import { useEffect, useState } from 'react'
import { useResource } from './scene/react'
import { readWorldProfile, setWorldProfiling } from './scene/sceneProfile'
import {
  Name,
  plugin,
  resource,
  Schedule,
  system,
  type Plugin,
  type World,
} from './world'

// bumps a few times a second so an open panel re-reads the world without re-rendering every tick
const Refresh = resource('js', 0)

function inspectorPlugin(): Plugin {
  return plugin('inspector', (world) => {
    let last = 0
    world.systems(
      system(
        (w) => {
          const now = performance.now()
          if (now - last < 250) return
          last = now
          w.set(Refresh, w.get(Refresh) + 1)
        },
        { schedule: Schedule.Last },
      ),
    )
  })
}

const format = (value: unknown): string =>
  Array.isArray(value)
    ? value.map((n) => (typeof n === 'number' ? +n.toFixed(3) : n)).join(', ')
    : typeof value === 'number'
      ? String(+value.toFixed(3))
      : String(value)

function Panel({ world }: { world: World }) {
  useResource(world, Refresh)
  const [selected, setSelected] = useState(0)
  useEffect(() => {
    setWorldProfiling(world, true)
    return () => setWorldProfiling(world, false)
  }, [world])
  const passes = readWorldProfile(world)
  const totalGpu = passes.reduce((sum, p) => sum + (p.gpuMs ?? 0), 0)
  const hasGpu = passes.some((p) => p.gpuMs !== null)
  const ids = Array.from(world.query(), (row) => row.id)
  const label = (id: number) => {
    const name = world.has(id, Name) ? world.entity(id).get(Name) : undefined
    return name ? `${name} #${id & 0xfffff}` : `#${id & 0xfffff}`
  }
  const components =
    selected && world.alive(selected) ? world.inspect(selected) : undefined
  return (
    <aside
      style={{
        position: 'absolute',
        top: 8,
        right: 8,
        bottom: 8,
        width: 320,
        overflow: 'auto',
        padding: 8,
        borderRadius: 8,
        background: 'rgba(16, 16, 20, 0.86)',
        color: '#e8e8ec',
        font: '11px/1.45 ui-monospace, monospace',
      }}
    >
      <header style={{ opacity: 0.7 }}>
        tick {world.tick}, {ids.length} entities
        {passes.length > 0
          ? hasGpu
            ? `, GPU ${totalGpu.toFixed(2)}ms`
            : `, ${passes.length} passes`
          : ''}
      </header>
      {passes.length > 0 && (
        <section style={{ marginTop: 6, marginBottom: 8 }}>
          <strong>passes</strong>
          {passes.map((p, index) => (
            <div
              key={`${p.name}-${index}`}
              style={{
                display: 'flex',
                justifyContent: 'space-between',
                gap: 6,
              }}
            >
              <span>{p.name.replace(/^world\./, '')}</span>
              <span style={{ opacity: 0.8 }}>
                {p.gpuMs !== null ? `${p.gpuMs.toFixed(2)}ms` : '—'} /{' '}
                {p.cpuMs.toFixed(2)}ms{p.draws ? ` (${p.draws})` : ''}
              </span>
            </div>
          ))}
        </section>
      )}
      <ul style={{ listStyle: 'none', margin: '6px 0', padding: 0 }}>
        {ids.map((id) => (
          <li key={id}>
            <button
              type="button"
              onClick={() => setSelected(id)}
              style={{
                all: 'unset',
                cursor: 'pointer',
                color: id === selected ? '#ffd35a' : undefined,
              }}
            >
              {label(id)}
            </button>
          </li>
        ))}
      </ul>
      {components &&
        Object.entries(components).map(([name, fields]) => (
          <section key={name} style={{ marginTop: 6 }}>
            <strong>{name}</strong>
            {Object.entries(fields).map(([field, value]) => (
              <div key={field} style={{ paddingLeft: 8 }}>
                {field}: {format(value)}
              </div>
            ))}
          </section>
        ))}
    </aside>
  )
}

/** dev-only live entity and component view; production builds keep none of it */
export const Inspector =
  process.env.NODE_ENV === 'production'
    ? {
        plugin: () => plugin('inspector', () => {}),
        Panel: (_: { world: World }) => null,
      }
    : { plugin: inspectorPlugin, Panel }
