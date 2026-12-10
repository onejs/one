import { iOS } from 'one/ios'
import * as UI from 'one/ui'
import type { VoyageControlsProps } from './voyageControlsContract'

export function VoyageControls({
  levels,
  level,
  onSelect,
  onStart,
}: VoyageControlsProps) {
  return (
    <>
      <UI.Menu.Root>
        <UI.Menu.Trigger
          aria-label={`Tide: ${level.title}`}
          style={{
            width: 240,
            height: 48,
            borderRadius: 24,
            display: 'flex',
            alignItems: 'center',
            justifyContent: 'center',
            backgroundColor: 'rgba(255, 252, 240, 0.24)',
            backdropFilter: 'blur(18px) saturate(1.6)',
            border: '1px solid rgba(255, 255, 255, 0.4)',
            color: '#fffaf0',
            fontSize: 17,
            fontWeight: '600',
          }}
        >
          Tide: {level.title}
        </UI.Menu.Trigger>
        <UI.Menu.Popup>
          {levels.map((item) => (
            <UI.Menu.Item key={item.id} onClick={() => onSelect(item.id)}>
              <UI.Menu.ItemIcon
                ios={{ name: item.id === level.id ? 'checkmark' : 'water.waves' }}
              />
              {item.title}
              <UI.Menu.ItemSubtitle>{item.subtitle}</UI.Menu.ItemSubtitle>
            </UI.Menu.Item>
          ))}
        </UI.Menu.Popup>
      </UI.Menu.Root>
      <iOS.Button
        label="Light the lamp"
        accessibilityLabel="Light the lamp"
        style={{ height: 56 }}
        swiftStyle={{ buttonStyle: 'glassProminent', controlSize: 'large' }}
        onPress={onStart}
      />
    </>
  )
}
