import { pseudoStates } from '../core/web/pcssContract'

const DISABLED = 1 << pseudoStates.indexOf('disabled')

// a form control's own disabled attribute, or a disabled fieldset or optgroup
// around it, as the core's cascade decides :disabled
export function domDisabled(instance: {
  node: number
  dom?: { props: { disabled?: boolean } }
  container: {
    nativeCSS?: object
    core: { cssReadState?(node: number): number }
  }
}) {
  const { container } = instance
  if (!container.nativeCSS || !container.core.cssReadState)
    return !!instance.dom?.props.disabled
  return !!(container.core.cssReadState(instance.node) & DISABLED)
}
