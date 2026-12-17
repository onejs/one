import { NativeSystemImage as MacImage } from '@one/runtime/macos/system-image'
import { forwardRef, type ComponentProps } from 'react'
import processColor from 'react-native/Libraries/StyleSheet/processColor'
import type { ColorValue } from 'react-native'

type Props = Omit<ComponentProps<typeof MacImage>, 'tintColor'> & {
  tintColor?: ColorValue
}

export const NativeSystemImage = forwardRef<unknown, Props>(function NativeSystemImage(
  { tintColor, ...props },
  ref,
) {
  return (
    <MacImage
      {...props}
      ref={ref}
      tintColor={typeof tintColor === 'string' ? tintColor : processColor(tintColor)}
    />
  )
})
