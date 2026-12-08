import { Children, isValidElement, type ReactElement } from 'react'
import { assertOneNativeChildren } from './containerChildren.native'
import { Picker as GeneratedPicker, Text } from './generated/Controls.native'
import type { TextProps } from './generated/controlTypes'
import type { PickerWithChildrenProps } from './pickerChildren'

// an option is a Text view whose swiftStyle tag is its value, so the adapter
// keeps anything else out with a javascript stack before Fabric ever mounts
// it. the native insertChild preconditions as the backstop.
export function Picker({
  children,
  selection,
  ...props
}: PickerWithChildrenProps): ReactElement {
  assertOneNativeChildren(children, 'iOS.Picker')
  const tags: string[] = []
  for (const child of Children.toArray(children)) {
    if (child === null || child === undefined || typeof child === 'boolean') continue
    if (!isValidElement<TextProps>(child) || child.type !== Text)
      throw new Error('iOS.Picker accepts iOS.Text elements as direct children')
    const tag = child.props.swiftStyle?.tag
    if (typeof tag !== 'string')
      throw new Error('iOS.Picker option text must set swiftStyle.tag to a string value')
    tags.push(tag)
  }
  if (!tags.length) throw new Error('iOS.Picker requires at least one iOS.Text child')
  if (new Set(tags).size !== tags.length)
    throw new Error('iOS.Picker option tags must be unique')
  if (!tags.includes(selection))
    throw new Error('iOS.Picker selection must match an option tag')
  return (
    <GeneratedPicker selection={selection} {...props}>
      {children}
    </GeneratedPicker>
  )
}
