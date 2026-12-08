import type { ViewProps } from '../style/nativeStyleTypes'
import type { AriaAttributes, AriaRole } from 'react'

type NativeAttribute =
  | 'testID'
  | 'nativeID'
  | 'accessible'
  | 'accessibilityLabel'
  | 'accessibilityHint'
  | 'accessibilityRole'
  | 'accessibilityState'
  | 'accessibilityValue'
  | 'accessibilityElementsHidden'
  | 'importantForAccessibility'
  | 'pointerEvents'

type ViewAttributes = Pick<
  AriaAttributes,
  | 'aria-label'
  | 'aria-description'
  | 'aria-hidden'
  | 'aria-disabled'
  | 'aria-selected'
  | 'aria-checked'
  | 'aria-expanded'
  | 'aria-busy'
  | 'aria-valuenow'
  | 'aria-valuemin'
  | 'aria-valuemax'
  | 'aria-valuetext'
> & {
  'data-testid'?: string
  id?: string
  role?: AriaRole
}

export type WebViewProps<Props = ViewProps> = Omit<
  Props,
  NativeAttribute | keyof ViewAttributes
> &
  ViewAttributes

const nativeRoles: Partial<Record<AriaRole, ViewProps['accessibilityRole']>> = {
  alert: 'alert',
  button: 'button',
  checkbox: 'checkbox',
  combobox: 'combobox',
  grid: 'grid',
  heading: 'header',
  img: 'image',
  link: 'link',
  menu: 'menu',
  menubar: 'menubar',
  menuitem: 'menuitem',
  none: 'none',
  presentation: 'none',
  progressbar: 'progressbar',
  radio: 'radio',
  radiogroup: 'radiogroup',
  scrollbar: 'scrollbar',
  searchbox: 'search',
  slider: 'adjustable',
  spinbutton: 'spinbutton',
  summary: 'summary',
  switch: 'switch',
  tab: 'tab',
  tablist: 'tablist',
  timer: 'timer',
  toolbar: 'toolbar',
}

function ariaBoolean(value: AriaAttributes['aria-hidden']) {
  return value === undefined ? undefined : value === true || value === 'true'
}

export function nativeViewProps<Props extends ViewAttributes>({
  'data-testid': testID,
  id: nativeID,
  role,
  'aria-label': accessibilityLabel,
  'aria-description': accessibilityHint,
  'aria-hidden': hidden,
  'aria-busy': busy,
  'aria-checked': checked,
  'aria-disabled': disabled,
  'aria-expanded': expanded,
  'aria-selected': selected,
  'aria-valuemin': min,
  'aria-valuemax': max,
  'aria-valuenow': now,
  'aria-valuetext': text,
  ...props
}: Props) {
  const accessibilityElementsHidden = ariaBoolean(hidden)
  return {
    ...props,
    testID,
    nativeID,
    accessibilityLabel,
    accessibilityHint,
    accessibilityRole: role && nativeRoles[role],
    accessibilityElementsHidden,
    importantForAccessibility: accessibilityElementsHidden
      ? ('no-hide-descendants' as const)
      : undefined,
    accessibilityState:
      busy === undefined &&
      checked === undefined &&
      disabled === undefined &&
      expanded === undefined &&
      selected === undefined
        ? undefined
        : {
            busy: ariaBoolean(busy),
            checked: checked === 'mixed' ? checked : ariaBoolean(checked),
            disabled: ariaBoolean(disabled),
            expanded: ariaBoolean(expanded),
            selected: ariaBoolean(selected),
          },
    accessibilityValue:
      min === undefined && max === undefined && now === undefined && text === undefined
        ? undefined
        : { min, max, now, text },
  }
}

export function viewAttributes({
  'data-testid': testID,
  id,
  role,
  'aria-label': label,
  'aria-description': description,
  'aria-hidden': hidden,
  'aria-busy': busy,
  'aria-checked': checked,
  'aria-disabled': disabled,
  'aria-expanded': expanded,
  'aria-selected': selected,
  'aria-valuemin': min,
  'aria-valuemax': max,
  'aria-valuenow': now,
  'aria-valuetext': text,
}: ViewAttributes): ViewAttributes {
  return {
    'data-testid': testID,
    id,
    role,
    'aria-label': label,
    'aria-description': description,
    'aria-hidden': hidden,
    'aria-busy': busy,
    'aria-checked': checked,
    'aria-disabled': disabled,
    'aria-expanded': expanded,
    'aria-selected': selected,
    'aria-valuemin': min,
    'aria-valuemax': max,
    'aria-valuenow': now,
    'aria-valuetext': text,
  }
}
