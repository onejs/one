import {
  Children,
  cloneElement,
  forwardRef,
  isValidElement,
  useImperativeHandle,
  useRef,
  type ReactNode,
} from 'react'
import NativePager, { Commands } from '../specs/OneNativePagerNativeComponent.native'
import { nativeViewProps } from '../viewAttributes'
import { validatePage, validatePager, type PagerProps, type PagerRef } from './pagerTypes'

function createPager(prepareChildren: (children: ReactNode) => ReactNode) {
  return forwardRef<PagerRef, PagerProps>(function Pager(
    { children, onPageScrollStateChanged, ...props },
    ref,
  ) {
    validatePager(props)
    const nativeRef = useRef<React.ElementRef<typeof NativePager>>(null)
    useImperativeHandle(
      ref,
      () => ({
        setPage(index) {
          validatePage(index)
          if (nativeRef.current) Commands.setPage(nativeRef.current, index)
        },
        setPageWithoutAnimation(index) {
          validatePage(index)
          if (nativeRef.current)
            Commands.setPageWithoutAnimation(nativeRef.current, index)
        },
        setScrollEnabled(enabled) {
          if (nativeRef.current)
            Commands.setScrollEnabledImperatively(nativeRef.current, enabled)
        },
        getNativeScrollRef() {
          return nativeRef.current
        },
      }),
      [],
    )
    return (
      <NativePager
        {...nativeViewProps(props)}
        ref={nativeRef}
        onPageScrollStateChanged={
          onPageScrollStateChanged
            ? ({ nativeEvent }) => {
                const state = nativeEvent.pageScrollState
                if (state === 'idle' || state === 'dragging' || state === 'settling')
                  onPageScrollStateChanged({ nativeEvent: { pageScrollState: state } })
              }
            : undefined
        }
      >
        {prepareChildren(children)}
      </NativePager>
    )
  })
}

export const PlainPager = createPager((children) => children)

export const Pager = createPager((children) =>
  Children.map(children, (child) => {
    if (!isValidElement<{ style?: unknown; collapsable?: boolean }>(child))
      throw new Error('Pager children must be React Native views')
    return cloneElement(child, {
      collapsable: false,
      style: [child.props.style, { position: 'absolute', width: '100%', height: '100%' }],
    })
  }),
)

export type {
  PagerProps,
  PagerRef,
  PagerScrollEvent,
  PagerSelectedEvent,
  PagerScrollStateEvent,
} from './pagerTypes'
