import { iOS } from 'one/ios'
import { SettingsMenu } from './SettingsMenu.ios'
import type { VoyageControlsProps } from './voyageControlsContract'

export function VoyageControls({
  levels,
  level,
  onSelect,
  onStart,
}: VoyageControlsProps) {
  return (
    <>
      <iOS.Picker
        label="Tide"
        selection={level.id}
        onSelectionChange={onSelect}
        style={{ width: '100%', maxWidth: 400, height: 32 }}
        swiftStyle={{ pickerStyle: 'segmented', colorScheme: 'dark' }}
      >
        {levels.map((item) => (
          <iOS.Text key={item.id} text={item.title} swiftStyle={{ tag: item.id }} />
        ))}
      </iOS.Picker>
      <p className="tide-subtitle">{level.subtitle}</p>
      <div className="launch">
        <iOS.Button
          label="Light the lamp"
          style={{ flex: 1, height: 56 }}
          swiftStyle={{
            buttonStyle: 'glassProminent',
            controlSize: 'extraLarge',
            buttonSizing: 'flexible',
            tint: '#ffd27a',
            foregroundStyle: '#2a1c08',
            colorScheme: 'dark',
          }}
          onPress={onStart}
        />
        <SettingsMenu />
      </div>
    </>
  )
}
