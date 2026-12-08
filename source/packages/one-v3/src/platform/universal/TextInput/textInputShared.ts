import { useEffect, useEffectEvent, useLayoutEffect, useRef, useState } from 'react'
import type {
  SDKKeyboardType,
  SDKSubmitLabel,
  SDKTextContentType,
} from '../../generated/controlTypes'
import type { TextInputProps } from './textInputTypes'
// web autocomplete tokens to the swiftStyle textContentType values, with off as
// null. unmapped tokens apply nothing: swiftStyle rejects unknown values, so
// unlike Expo this never passes one through.
const autoCompleteMap: Record<string, SDKTextContentType | null> = {
  'additional-name': 'middleName',
  'address-line1': 'streetAddressLine1',
  'address-line2': 'streetAddressLine2',
  bday: 'birthdate',
  'bday-day': 'birthdateDay',
  'bday-month': 'birthdateMonth',
  'bday-year': 'birthdateYear',
  'cc-additional-name': 'creditCardName',
  'cc-csc': 'creditCardSecurityCode',
  'cc-exp': 'creditCardExpiration',
  'cc-exp-month': 'creditCardExpirationMonth',
  'cc-exp-year': 'creditCardExpirationYear',
  'cc-family-name': 'creditCardFamilyName',
  'cc-given-name': 'creditCardGivenName',
  'cc-name': 'creditCardName',
  'cc-number': 'creditCardNumber',
  'cc-type': 'creditCardType',
  country: 'countryName',
  'country-name': 'countryName',
  'current-password': 'password',
  email: 'emailAddress',
  'family-name': 'familyName',
  'given-name': 'givenName',
  honorific: 'namePrefix',
  'honorific-prefix': 'namePrefix',
  'honorific-suffix': 'nameSuffix',
  name: 'name',
  'new-password': 'newPassword',
  nickname: 'nickname',
  off: null,
  'one-time-code': 'oneTimeCode',
  organization: 'organizationName',
  'organization-title': 'jobTitle',
  password: 'password',
  'postal-code': 'postalCode',
  tel: 'telephoneNumber',
  'tel-area-code': 'telephoneNumber',
  'tel-country-code': 'telephoneNumber',
  'tel-extension': 'telephoneNumber',
  'tel-local': 'telephoneNumber',
  'tel-local-prefix': 'telephoneNumber',
  'tel-local-suffix': 'telephoneNumber',
  'tel-national': 'telephoneNumber',
  url: 'URL',
  username: 'username',
}

export function autoCompleteToTextContentType(
  autoComplete: string | undefined,
): SDKTextContentType | null | undefined {
  if (!autoComplete) return undefined
  return autoCompleteMap[autoComplete]
}

export function iosKeyboardType(
  value: NonNullable<TextInputProps['inputMode']>,
): SDKKeyboardType {
  switch (value) {
    case 'url':
      return 'URL'
    case 'tel':
      return 'phonePad'
    case 'email':
      return 'emailAddress'
    case 'numeric':
    case 'decimal':
      return 'decimalPad'
    case 'search':
      return 'webSearch'
    default:
      return 'default'
  }
}

export function iosSubmitLabel(
  value: NonNullable<TextInputProps['enterKeyHint']>,
): SDKSubmitLabel {
  return value === 'enter' || value === 'previous' ? 'return' : value
}

// maxLength enforcement shared by platforms without a native clamp. a
// non-positive or missing limit means unlimited.
export function applyMaxLength(text: string, maxLength?: number): string {
  if (maxLength == null || maxLength <= 0) return text
  return text.length > maxLength ? text.slice(0, maxLength) : text
}

// focus state for the native fields. the controlled protocol never echoes a
// requested value back as an event, so a focus or blur this side asks for
// (ref.focus(), ref.blur(), autoFocus) reports its own transition here, and
// native events report only the changes the user makes. each transition
// reaches onFocus or onBlur exactly once.
export function useTextInputFocus({
  autoFocus,
  editable,
  onFocus,
  onBlur,
}: {
  autoFocus: boolean | undefined
  editable: boolean
  onFocus: (() => void) | undefined
  onBlur: (() => void) | undefined
}) {
  const [focused, setFocused] = useState(autoFocus ?? false)
  const [focusRevision, setFocusRevision] = useState(0)
  const isFocusedRef = useRef(false)
  const latest = useRef({ editable, onFocus, onBlur })
  useLayoutEffect(() => {
    latest.current = { editable, onFocus, onBlur }
  }, [editable, onFocus, onBlur])

  const report = (next: boolean) => {
    if (isFocusedRef.current === next) return
    isFocusedRef.current = next
    if (next) latest.current.onFocus?.()
    else latest.current.onBlur?.()
  }
  const request = (next: boolean) => {
    // a disabled field cannot take focus, so asking for it changes nothing.
    if (next && !latest.current.editable) return
    setFocused(next)
    setFocusRevision((revision) => revision + 1)
    report(next)
  }

  const reportAutoFocus = useEffectEvent(() => {
    if (autoFocus && latest.current.editable) report(true)
  })
  useEffect(() => {
    reportAutoFocus()
  }, [])

  return {
    focused,
    focusRevision,
    focus: () => request(true),
    blur: () => request(false),
    isFocused: () => isFocusedRef.current,
    handleFocusChange: (next: boolean) => {
      setFocused(next)
      report(next)
    },
  }
}
