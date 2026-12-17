import { NativeContainerHost } from '@one/runtime/ios/native-container'
import type { ViewStyle as OneViewStyle } from '../../../one-v3/src/style/nativeStyleTypes'
import type { SootSimStyle, StyleProp } from '../../src/engine/types'
import type { ContainerEvent } from '@one/runtime/ios/container-events'
import type { CoreViewProps } from '@one/runtime/react-native/View'
import type { PeachInstance } from '@one/runtime/web/react-client'
import type { ReactNode, RefAttributes, RefObject } from 'react'
import type { ViewProps as RNViewProps, ViewStyle as RNViewStyle } from 'react-native'

export type { ContainerEvent } from '@one/runtime/ios/container-events'

type Props = Omit<CoreViewProps, 'style'> &
  Omit<RNViewProps, keyof CoreViewProps | 'style'> & {
    style?: StyleProp<SootSimStyle | OneViewStyle | Readonly<Partial<RNViewStyle>>>
    kind: string
    children?: ReactNode
    controller: RefObject<{
      send(spec: object): void
    } | null>
    onEvent(event: ContainerEvent): void
    pressKeepsFocus?: boolean
  }

export const NativeContainer: (props: Props & RefAttributes<PeachInstance>) => ReactNode =
  NativeContainerHost
