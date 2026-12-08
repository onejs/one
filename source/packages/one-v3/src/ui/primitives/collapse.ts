import { useLayoutEffect, useRef, useState } from 'react'
import { animationsFinished } from './transitions'

// a panel that expands in place, as Collapsible and each Accordion item do. a
// closed panel is `hidden` at once, so the app's css runs its exit, such as a
// height transition with `interpolate-size` and a discrete `display`
// transition, and its enter from `@starting-style`. a panel that unmounts when
// closed leaves once that exit has finished.
export function useCollapsePanel(open: boolean) {
  const element = useRef<HTMLElement>(null)
  const [shown, setShown] = useState(open)
  if (open && !shown) setShown(true)
  useLayoutEffect(() => {
    const panel = element.current
    if (open || !shown || !panel) return
    let live = true
    void animationsFinished(panel).then(() => {
      if (live) setShown(false)
    })
    return () => {
      live = false
    }
  }, [open, shown])
  return { element, shown }
}

// tells the trigger its panel's id while the panel is in the page, so its
// aria-controls never names a panel that is not there, nor the wrong id
export function useControlledPanel(
  rendered: boolean,
  id: string,
  report: (id: string | undefined) => void,
) {
  useLayoutEffect(() => {
    if (!rendered) return
    report(id)
    return () => report(undefined)
  }, [rendered, id, report])
}
