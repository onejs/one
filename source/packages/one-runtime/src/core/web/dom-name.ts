import type { PeachInstance } from '../../web/react-client'

// the name each native control was configured with: its label's text or element can change in
// a commit that leaves the control alone
const named = new WeakMap<PeachInstance['container'], Map<PeachInstance, string>>()
let hasNamedControls = false

// a native control's name from the core's own computation (aria-labelledby, <label for>, a
// wrapping <label>), else its aria-label where the core computes none
export function domControlName(instance: PeachInstance, native = true) {
  const props = instance.dom?.props
  const name = native
    ? instance.container.core.accessibilityName?.(instance.node)
    : undefined
  let controls = named.get(instance.container)
  if (!name) {
    controls?.delete(instance)
    return { label: props?.['aria-label'] ?? '', hint: props?.['aria-description'] }
  }
  const hint = name.description || undefined
  if (!controls) {
    hasNamedControls = true
    named.set(instance.container, (controls = new Map()))
  }
  controls.set(instance, `${name.name}\0${hint ?? ''}`)
  return { label: name.name, hint }
}

export function forgetDOMControlName(instance: PeachInstance) {
  if (!hasNamedControls) return
  named.get(instance.container)?.delete(instance)
}

export function renamedDOMControls(container: PeachInstance['container']) {
  if (!hasNamedControls) return []
  const controls = named.get(container)
  if (!controls) return []
  return [...controls].flatMap(([instance, key]) => {
    const name = container.core.accessibilityName?.(instance.node)
    return name && `${name.name}\0${name.description || ''}` !== key ? [instance] : []
  })
}
