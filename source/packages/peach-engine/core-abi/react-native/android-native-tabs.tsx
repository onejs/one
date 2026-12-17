import { AndroidTabsContainer, AndroidTabsScreen } from '@one/runtime/android/native-tabs'
import { forwardRef, type ComponentPropsWithoutRef } from 'react'
import processColor from 'react-native/Libraries/StyleSheet/processColor'
import type { PeachInstance } from '@one/runtime/web/react-client'
import type { NativeProps } from 'react-native-screens/src/fabric/tabs/TabsHostAndroidNativeComponent'

type Host = Omit<ComponentPropsWithoutRef<typeof AndroidTabsContainer>, 'background'> &
  Pick<NativeProps, 'nativeContainerBackgroundColor'>

export const RNSTabsHostAndroid = forwardRef<PeachInstance, Host>(
  function RNSTabsHostAndroid({ nativeContainerBackgroundColor, ...props }, ref) {
    return (
      <AndroidTabsContainer
        {...props}
        ref={ref}
        background={processColor(nativeContainerBackgroundColor)}
      />
    )
  },
)

export { AndroidTabsScreen as RNSTabsScreenAndroid }
