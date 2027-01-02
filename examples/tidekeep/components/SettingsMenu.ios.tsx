import { iOS } from 'one/ios'
import * as UI from 'one/ui'
import { changeSettings, haptics, useSettings } from '../game/settings'

export function SettingsMenu() {
  const { sound, haptics: feel, graphics } = useSettings()
  return (
    <iOS.Menu
      accessibilityLabel="Settings"
      testID="settings"
      style={{ width: 56, height: 56 }}
      items={[
        {
          type: 'toggle',
          id: 'sound',
          title: 'Sound',
          systemImage: 'speaker.wave.2.fill',
          values: [sound],
        },
        {
          type: 'toggle',
          id: 'haptics',
          title: 'Haptics',
          systemImage: 'iphone.radiowaves.left.and.right',
          values: [feel],
        },
        { type: 'divider', id: 'line' },
        {
          type: 'picker',
          id: 'graphics',
          title: 'Graphics',
          systemImage: 'sparkles',
          selection: graphics,
          children: [
            { type: 'action', id: 'high', title: 'High' },
            { type: 'action', id: 'medium', title: 'Medium' },
            { type: 'action', id: 'low', title: 'Low' },
          ],
        },
      ]}
      onAction={() => {}}
      onValueChange={(id, value) => {
        changeSettings(id === 'sound' ? { sound: value } : { haptics: value })
        haptics.selection()
      }}
      onPickerChange={(_, value) =>
        changeSettings({
          graphics: value === 'medium' || value === 'low' ? value : 'high',
        })
      }
    >
      <div className="settings">
        <UI.Glass
          style={{
            position: 'absolute',
            inset: 0,
            borderRadius: 28,
            pointerEvents: 'none',
          }}
        />
        <iOS.Image
          systemName="gearshape.fill"
          swiftStyle={{
            fontSize: 20,
            fontWeight: 'semibold',
            foregroundStyle: '#fff8ea',
          }}
        />
      </div>
    </iOS.Menu>
  )
}
