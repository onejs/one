import type { SwiftUIControlLayout } from '../../globals/swift-ui-fields'

const layouts = new Map<string, SwiftUIControlLayout>()

// a control's layout as the host answers it, asked once per control; null when the host
// does not link the control
export function swiftUILayout(name: string) {
  const known = layouts.get(name)
  if (known) return known
  const layout = __peachCall('swiftUIControl', name)
  if (layout) layouts.set(name, layout)
  return layout
}
