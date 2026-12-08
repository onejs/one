import { Text as IOSText } from '../platform/generated/Controls.native'
import { Picker as IOSPicker } from '../platform/pickerChildren.native'
import { NativeList } from './tabsNative'
import type { TabsListProps } from './tabsTypes'

export { Root, Panel, Tab, Indicator } from './tabsNative'
export type * from './tabsTypes'

export function List(props: TabsListProps) {
  return (
    <NativeList
      {...props}
      renderSegments={(segments, value, label, select) =>
        segments.length === 0 ? null : (
          <IOSPicker
            selection={value ?? ''}
            onSelectionChange={(next: string) => {
              // a disabled tab is never chosen, whether or not the system dims its segment
              if (segments.some((segment) => segment.value === next && segment.disabled))
                return
              select(next)
            }}
            label={label}
            style={{ width: '100%' }}
            swiftStyle={{ pickerStyle: 'segmented', labelsHidden: true }}
          >
            {segments.map((segment) => (
              <IOSText
                key={segment.value}
                text={segment.title}
                swiftStyle={{
                  tag: segment.value,
                  disabled: segment.disabled || undefined,
                }}
              />
            ))}
          </IOSPicker>
        )
      }
    />
  )
}
