import {
  nativeAccessibility,
  accessibilityAction,
} from '@one/runtime/native/accessibility'
import { nativeRef } from '@one/runtime/native/ref'
import { nativeLayoutEvent } from '@one/runtime/native/view-host'
import {
  DEFAULT_PARAGRAPH,
  Ellipsize,
  GestureState,
  RecognizerKind,
} from '@one/runtime/web/coreContract'
import { Text as CoreText, type PeachInstance } from '@one/runtime/web/react-client'
import { forwardRef, useImperativeHandle, useRef } from 'react'
import { useNativeResponder } from './gesture-responder'
import type { TextProps } from './Text'

const tap = { kind: RecognizerKind.tap }

export const NativeText = forwardRef<unknown, TextProps>(function NativeText(props, ref) {
  const instance = useRef<PeachInstance>(null)
  const responder = useNativeResponder(props, instance)
  useImperativeHandle(ref, () => nativeRef(instance.current!))
  const { numberOfLines, ellipsizeMode, adjustsFontSizeToFit, minimumFontScale } = props
  const { allowFontScaling, maxFontSizeMultiplier, dynamicTypeRamp } = props
  const accessibilityProps = {
    ...props,
    onAccessibilityTap: props.onAccessibilityTap ?? props.onPress,
  }
  const paragraph =
    numberOfLines == null &&
    ellipsizeMode == null &&
    adjustsFontSizeToFit == null &&
    minimumFontScale == null &&
    props.selectable !== true
      ? undefined
      : {
          ...DEFAULT_PARAGRAPH,
          // BaseParagraphProps: a negative maximumNumberOfLines is unlimited
          numberOfLines: Math.max(0, Math.trunc(numberOfLines ?? 0)),
          ellipsizeMode:
            ellipsizeMode === 'head'
              ? Ellipsize.head
              : ellipsizeMode === 'middle'
                ? Ellipsize.middle
                : ellipsizeMode === 'clip'
                  ? Ellipsize.clip
                  : Ellipsize.tail,
          adjustsFontSizeToFit: adjustsFontSizeToFit === true,
          minimumFontScale: typeof minimumFontScale === 'number' ? minimumFontScale : 0,
          selectable: props.selectable === true,
        }
  return (
    <CoreText
      ref={instance}
      onFrame={
        props.onLayout
          ? ({ frame }) => props.onLayout(nativeLayoutEvent(instance.current, frame))
          : undefined
      }
      accessibility={nativeAccessibility({
        ...accessibilityProps,
        accessible:
          props.accessible ?? (accessibilityProps.onAccessibilityTap ? true : undefined),
      })}
      onAccessibilityAction={(event) =>
        accessibilityAction(accessibilityProps, event.action, instance.current)
      }
      paragraph={paragraph}
      rnStyle={
        allowFontScaling == null &&
        maxFontSizeMultiplier == null &&
        dynamicTypeRamp == null
          ? props.style
          : [
              props.style,
              {
                _allowFontScaling: allowFontScaling ?? undefined,
                _maxFontSizeMultiplier: maxFontSizeMultiplier ?? undefined,
                _dynamicTypeRamp: dynamicTypeRamp,
              },
            ]
      }
      onTouch={responder.onTouch}
      recognizer={responder.recognizer ?? (props.onPress ? tap : undefined)}
      onGesture={
        responder.recognizer
          ? undefined
          : (event) => {
              if (event.state === GestureState.ended) props.onPress?.()
            }
      }
    >
      {props.children}
    </CoreText>
  )
})
