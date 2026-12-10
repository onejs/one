import { One } from 'one'
import type { VoyageControlsProps } from './voyageControlsContract'
import type { CSSProperties } from 'one/jsx'

const glass: CSSProperties = {
  width: 240,
  borderRadius: 24,
  backgroundColor: 'rgba(25, 30, 56, 0.54)',
  border: '1px solid rgba(255, 255, 255, 0.4)',
  backdropFilter: 'blur(18px) saturate(1.6)',
  color: '#fffaf0',
  colorScheme: 'dark',
  fontFamily: 'system-ui',
  fontSize: 17,
  fontWeight: '600',
}

export function VoyageControls({
  levels,
  level,
  onSelect,
  onStart,
}: VoyageControlsProps) {
  return (
    <>
      <select
        aria-label="Tide"
        value={level.id}
        onChange={(event) => {
          const target: unknown = event.currentTarget
          if (
            target &&
            typeof target === 'object' &&
            'value' in target &&
            typeof target.value === 'string'
          ) {
            onSelect(target.value)
          }
        }}
        style={{ ...glass, height: 48, paddingInline: 20 }}
      >
        {levels.map((item) => (
          <option key={item.id} value={item.id}>
            {item.title}
          </option>
        ))}
      </select>
      <button
        type="button"
        onClick={onStart}
        style={{
          ...glass,
          height: 56,
          backgroundColor: 'rgba(255, 209, 133, 0.86)',
          color: '#241c32',
          ...(One.platform === 'web' && { cursor: 'pointer' }),
        }}
      >
        Light the lamp
      </button>
    </>
  )
}
