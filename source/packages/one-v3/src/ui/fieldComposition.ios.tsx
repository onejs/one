import { use } from 'react'
import { systemColor } from '../platform/color/systemColor.ios'
import { InsideContainer } from '../platform/containerChildren.native'
import { VStack } from '../platform/Containers.native'
import { Text } from '../platform/generated/Controls.native'
import { textOf } from './parts'
import type { ComposedFieldPartProps } from './fieldTypes'

function ComposedFieldPart({ part, children, testID }: ComposedFieldPartProps) {
  const nativeTestID = testID === undefined ? undefined : String(testID)
  if (part === 'root') {
    return (
      <VStack alignment="leading" testID={nativeTestID}>
        {children}
      </VStack>
    )
  }
  return (
    <Text
      text={textOf(children)}
      testID={nativeTestID}
      swiftStyle={
        part === 'label'
          ? undefined
          : {
              font: 'footnote',
              foregroundStyle:
                part === 'error' ? systemColor.systemRed : systemColor.secondaryLabel,
            }
      }
    />
  )
}

export function useComposedFieldPart() {
  return use(InsideContainer) ? ComposedFieldPart : null
}
