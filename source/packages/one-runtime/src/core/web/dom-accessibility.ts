// how iOS exposes an accessibility role Chromium's tree names: a trait or a
// container type, as WebKit maps roles on iOS. the core derives each HTML
// element's record (native/core/dom/element_accessibility.cpp); the HTML
// conformance harness maps Chromium's roles with this to compare

import { AccessibilityContainer, AccessibilityRole } from '../../web/coreContract'

type AriaValue = string | number | boolean
export type AriaStateProps = {
  'aria-pressed'?: AriaValue
  'aria-current'?: AriaValue
  'aria-haspopup'?: AriaValue
  'aria-orientation'?: string
  'aria-required'?: AriaValue
  'aria-invalid'?: AriaValue
  'aria-level'?: AriaValue
  'aria-readonly'?: AriaValue
  'aria-multiselectable'?: AriaValue
  'aria-posinset'?: AriaValue
  'aria-setsize'?: AriaValue
  'aria-rowcount'?: AriaValue
  'aria-colcount'?: AriaValue
  'aria-rowindex'?: AriaValue
  'aria-colindex'?: AriaValue
}

const TRAITS: Record<string, number> = {
  button: AccessibilityRole.button,
  checkbox: AccessibilityRole.checkbox,
  heading: AccessibilityRole.header,
  image: AccessibilityRole.image,
  link: AccessibilityRole.link,
  menuitem: AccessibilityRole.button,
  menuitemcheckbox: AccessibilityRole.checkbox,
  menuitemradio: AccessibilityRole.radio,
  progressbar: AccessibilityRole.progressBar,
  radio: AccessibilityRole.radio,
  searchbox: AccessibilityRole.search,
  slider: AccessibilityRole.adjustable,
  switch: AccessibilityRole.switch,
  tab: AccessibilityRole.tab,
  tablist: AccessibilityRole.tabBar,
}
const CONTAINERS: Record<string, number> = {
  DescriptionList: AccessibilityContainer.list,
  directory: AccessibilityContainer.list,
  list: AccessibilityContainer.list,
  group: AccessibilityContainer.semanticGroup,
  grid: AccessibilityContainer.dataTable,
  table: AccessibilityContainer.dataTable,
  treegrid: AccessibilityContainer.dataTable,
  banner: AccessibilityContainer.landmark,
  complementary: AccessibilityContainer.landmark,
  contentinfo: AccessibilityContainer.landmark,
  form: AccessibilityContainer.landmark,
  main: AccessibilityContainer.landmark,
  navigation: AccessibilityContainer.landmark,
  region: AccessibilityContainer.landmark,
  search: AccessibilityContainer.landmark,
}

// how iOS exposes a role: the trait the core's record carries and the
// container type its view takes
export function nativeRole(role: string) {
  return { role: TRAITS[role] ?? 0, container: CONTAINERS[role] ?? 0 }
}
