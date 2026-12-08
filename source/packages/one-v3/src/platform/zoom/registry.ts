import {
  cloneElement,
  isValidElement,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
  type ReactElement,
  type ReactNode,
  type Ref,
} from 'react'
import { useMergedRefs } from '../../ui/parts'
import { Values, type Value } from '../values'

export interface ZoomSourceProps {
  id: string
  children?: ReactNode
}

type RegisteredSource = {
  element: HTMLElement
  opacity: Value<number>
  children: ReactNode
}

type SourceChildProps = { ref?: Ref<HTMLElement>; motion?: object }

const sources = new Map<string, RegisteredSource>()

export function zoomSource(id: string) {
  return sources.get(id)
}

function sourceChild(children: ReactNode): ReactElement<SourceChildProps> {
  if (!isValidElement<SourceChildProps>(children))
    throw new Error('Zoom.Source needs one child element')
  return children
}

// the source adds no box: its one child is the view a zoom grows out of, so the
// child takes the ref the zoom measures and the opacity it fades. the zoom renders
// a copy of the children riding its frame, so the source hands them over on every commit
export function useZoomSource(id: string, children: ReactNode) {
  const child = sourceChild(children)
  const element = useRef<HTMLElement>(null)
  const ref = useMergedRefs(element, child.props.ref)
  const [opacity] = useState(() => Values.value(1))
  const motion = useMemo(
    () => ({ ...child.props.motion, opacity }),
    [child.props.motion, opacity],
  )
  useLayoutEffect(() => {
    const current = element.current
    if (!current) return
    const source = { element: current, opacity, children }
    sources.set(id, source)
    return () => {
      if (sources.get(id) === source) sources.delete(id)
    }
  })
  return cloneElement(child, { ref, motion })
}
