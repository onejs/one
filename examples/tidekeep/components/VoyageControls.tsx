import type { VoyageControlsProps } from './voyageControlsContract'

export function VoyageControls({
  levels,
  level,
  onSelect,
  onStart,
}: VoyageControlsProps) {
  return (
    <>
      <div className="glass tides" role="radiogroup" aria-label="Tide">
        {levels.map((item) => (
          <button
            key={item.id}
            type="button"
            role="radio"
            aria-checked={item.id === level.id}
            className={item.id === level.id ? 'tide tide-selected' : 'tide'}
            onClick={() => onSelect(item.id)}
          >
            {item.title}
          </button>
        ))}
      </div>
      <p className="tide-subtitle">{level.subtitle}</p>
      <button type="button" className="cta" onClick={onStart}>
        Light the lamp
      </button>
    </>
  )
}
