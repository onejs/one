import { style } from '@one/runtime/web/client'
import { Observe } from '@one/runtime/web/coreContract'
import { Image, type PeachInstance } from '@one/runtime/web/react-client'
import { useLayoutEffect, useRef } from 'react'

export function NativeGPU() {
  const ref = useRef<PeachInstance>(null)
  useLayoutEffect(() => {
    if (ref.current) __peachCall('gpu', ref.current.node)
  }, [])
  return <Image ref={ref} observe={Observe.frame} style={[style.point('height', 160)]} />
}
