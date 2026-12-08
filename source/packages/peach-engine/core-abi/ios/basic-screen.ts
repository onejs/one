import { style } from '@one/runtime/web/client'
import {
  GestureState,
  RecognizerKind,
  type PeachDevice,
} from '@one/runtime/web/coreContract'
import { Box, Text } from '@one/runtime/web/react-client'
import { createElement as h, useState, type ComponentType } from 'react'
import type { ToggleProps } from '@one/runtime/ios/native-toggle'

type BasicScreenProps = {
  device: PeachDevice
  Toggle: ComponentType<ToggleProps>
  GPU: ComponentType
}

export function BasicScreen({ device, Toggle, GPU }: BasicScreenProps) {
  const [pushed, setPushed] = useState(false)
  const [toggle, setToggle] = useState({ value: true, acknowledged: 0, revision: 0 })
  return h(
    Box,
    {
      style: [
        style.number('flex', 1),
        style.rgb('backgroundColor', 0xf5f5f7),
        style.point('paddingTop', device.safeTop + 24),
        style.point('paddingHorizontal', 24),
        style.point('gap', 24),
      ],
    },
    h(
      Text,
      {
        style: [
          style.number('fontSize', 32),
          style.point('height', 44),
          style.rgb('color', 0x161619),
        ],
      },
      pushed ? 'Details' : 'One',
    ),
    h(
      Box,
      {
        style: [
          style.point('height', 56),
          style.rgb('backgroundColor', 0x2665ef),
          style.ordinal('justifyContent', 'center'),
          style.point('paddingHorizontal', 20),
        ],
        recognizer: { kind: RecognizerKind.tap },
        onGesture(event) {
          if (event.state === GestureState.ended) setPushed(!pushed)
        },
      },
      h(
        Text,
        {
          style: [
            style.point('height', 28),
            style.number('fontSize', 20),
            style.rgb('color', 0xffffff),
          ],
        },
        pushed ? 'Back' : 'Push',
      ),
    ),
    h(Toggle, {
      label: 'Enabled',
      ...toggle,
      onChange(value, acknowledged, revision) {
        setToggle({ value, acknowledged, revision })
      },
    }),
    h(GPU),
    ...(pushed
      ? Array.from({ length: 8 }, (_, index) =>
          h(
            Box,
            {
              key: index,
              style: [
                style.point('height', 44),
                style.rgb('backgroundColor', 0xffffff),
                style.ordinal('justifyContent', 'center'),
                style.point('paddingHorizontal', 16),
              ],
            },
            h(
              Text,
              { style: [style.point('height', 24), style.number('fontSize', 18)] },
              `Row ${index + 1}`,
            ),
          ),
        )
      : []),
  )
}
