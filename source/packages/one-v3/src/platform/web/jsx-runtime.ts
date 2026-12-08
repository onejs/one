import * as React from 'react/jsx-runtime'
import { motionProps } from './motionProps'

export const { Fragment } = React
export const jsx: typeof React.jsx = (type, props, key) =>
  React.jsx(type, motionProps(type, props), key)
export const jsxs: typeof React.jsxs = (type, props, key) =>
  React.jsxs(type, motionProps(type, props), key)
