import { useState } from 'react'
import { StyleSheet, View } from 'react-native'
import NativeKotlinHost from '../specs/OneKotlinHostNativeComponent.native'
import { useNativeSourceProps } from './wireProps.native'
import type { KotlinSourceViewProps } from './viewTypes'

export type { KotlinSourceViewProps } from './viewTypes'

export function KotlinSourceView({
  source,
  view,
  contractHash,
  props,
  wires,
}: KotlinSourceViewProps) {
  const keyed = useNativeSourceProps(props, wires, view !== '')
  const [contentSize, setContentSize] = useState<{ width: number; height: number }>()
  return (
    <View style={props.style} collapsable={false}>
      {/* yoga uses the natural child size while retaining parent flex and stretch. */}
      <View pointerEvents="none" style={contentSize} />
      <NativeKotlinHost
        source={source}
        view={view}
        contractHash={contractHash}
        props={keyed.text}
        onHostEvent={keyed.onHostEvent}
        onHostSizeChange={(event) => {
          setContentSize({
            width: event.nativeEvent.width,
            height: event.nativeEvent.height,
          })
        }}
        style={StyleSheet.absoluteFill}
      />
    </View>
  )
}
