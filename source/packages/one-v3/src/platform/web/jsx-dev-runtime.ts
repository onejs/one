import * as React from 'react/jsx-dev-runtime'
import { motionProps } from './motionProps'

export const { Fragment } = React
export const jsxDEV: typeof React.jsxDEV = (type, props, key, ...dev) =>
  React.jsxDEV(type, motionProps(type, props), key, ...dev)
