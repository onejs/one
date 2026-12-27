import React from 'react'
import { motionProps } from './motionProps'

export * from 'react'

export function cloneElement(child, props, ...children) {
  if (typeof child?.type === 'string' && props && 'motion' in props)
    props = motionProps(child.type, {
      style: child.props.style,
      ref: child.props.ref,
      ...props,
    })
  return React.cloneElement(child, props, ...children)
}

export default { ...React, cloneElement }
