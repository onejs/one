import {
  Children,
  createContext,
  Fragment,
  isValidElement,
  type ComponentType,
  type ReactElement,
  type ReactNode,
} from 'react'
import { isReactNativeChild } from './swiftUIRuntime.native'

// a slot only works where SwiftUI proposes its box, so containers mark their children
// and a slot marks its own React Native subtree as outside again.
export const InsideContainer = createContext(false)

export function isElementOf<Props>(
  child: ReactNode,
  component: ComponentType<Props>,
): child is ReactElement<Props> {
  return isValidElement<Props>(child) && child.type === component
}

export function assertOneNativeChildren(children: ReactNode, owner: string) {
  for (const child of Children.toArray(children)) {
    if (child === null || child === undefined || typeof child === 'boolean') continue
    if (typeof child === 'string' || typeof child === 'number')
      throw new Error(`${owner} takes SwiftUI children, not raw text or numbers`)
    if (!isValidElement<{ children?: ReactNode }>(child)) continue
    // a fragment mounts its contents directly, so its children are checked too.
    if (child.type === Fragment) {
      assertOneNativeChildren(child.props.children, owner)
      continue
    }
    if (typeof child.type === 'string' || isReactNativeChild(child.type))
      throw new Error(
        `${owner} takes SwiftUI children; move React Native content into Swift.Slot`,
      )
  }
}
