import { codegenNativeComponent, type HostComponent, type ViewProps } from 'react-native'

type Action = {
  title: string
  color?: string
  destructive?: boolean
  ios?: { icon: string }
}

type SwipeableProps = ViewProps & {
  leading: readonly Action[]
  trailing: readonly Action[]
  fullSwipe: { leading: boolean; trailing: boolean }
  onAction: (edge: 'leading' | 'trailing', index: number) => void
}

const OneNativeSwipeable: HostComponent<SwipeableProps> =
  codegenNativeComponent('OneNativeSwipeable')

export default OneNativeSwipeable
