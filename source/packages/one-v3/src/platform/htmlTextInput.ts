const keyboards = {
  none: 'default',
  text: 'default',
  decimal: 'decimalPad',
  numeric: 'numberPad',
  tel: 'phonePad',
  search: 'webSearch',
  email: 'emailAddress',
  url: 'URL',
} as const

const types = {
  text: 'default',
  password: 'default',
  search: 'webSearch',
  email: 'emailAddress',
  url: 'URL',
  tel: 'phonePad',
  number: 'decimalPad',
} as const

export type TextInputType = keyof typeof types

const returns = {
  enter: 'return',
  done: 'done',
  go: 'go',
  next: 'next',
  search: 'search',
  send: 'send',
} as const

const capitalizations = {
  off: 'never',
  none: 'never',
  on: 'sentences',
  sentences: 'sentences',
  words: 'words',
  characters: 'characters',
} as const

// UIKit names for the HTML autocomplete field tokens
const contentTypes = {
  name: 'name',
  'honorific-prefix': 'namePrefix',
  'given-name': 'givenName',
  'additional-name': 'middleName',
  'family-name': 'familyName',
  'honorific-suffix': 'nameSuffix',
  nickname: 'nickname',
  'organization-title': 'jobTitle',
  organization: 'organizationName',
  'street-address': 'fullStreetAddress',
  'address-line1': 'streetAddressLine1',
  'address-line2': 'streetAddressLine2',
  'address-level2': 'addressCity',
  'address-level1': 'addressState',
  'country-name': 'countryName',
  'postal-code': 'postalCode',
  'cc-name': 'creditCardName',
  'cc-number': 'creditCardNumber',
  'cc-exp': 'creditCardExpiration',
  'cc-exp-month': 'creditCardExpirationMonth',
  'cc-exp-year': 'creditCardExpirationYear',
  'cc-csc': 'creditCardSecurityCode',
  'cc-type': 'creditCardType',
  bday: 'birthdate',
  'bday-day': 'birthdateDay',
  'bday-month': 'birthdateMonth',
  'bday-year': 'birthdateYear',
  tel: 'telephoneNumber',
  email: 'emailAddress',
  url: 'URL',
  username: 'username',
  'current-password': 'password',
  'new-password': 'newPassword',
  'one-time-code': 'oneTimeCode',
} as const

function lookup<T>(table: Readonly<Record<string, T>>, key: string | undefined) {
  return key && Object.hasOwn(table, key) ? table[key] : undefined
}

export function htmlTextInputTraits(
  type: TextInputType,
  {
    inputMode,
    enterKeyHint,
    autoComplete,
    autoCapitalize,
    autoCorrect,
  }: {
    inputMode?: string
    enterKeyHint?: string
    autoComplete?: string
    autoCapitalize?: string
    autoCorrect?: string
  },
) {
  const literal = type === 'email' || type === 'url' || type === 'password'
  const tokens = autoComplete?.toLowerCase().trim().split(/\s+/)
  const autocomplete = tokens?.at(tokens.at(-1) === 'webauthn' ? -2 : -1)
  return {
    keyboardType: lookup(keyboards, inputMode?.toLowerCase()) ?? types[type],
    submitLabel:
      lookup(returns, enterKeyHint?.toLowerCase()) ??
      (type === 'search' ? 'search' : undefined),
    textInputAutocapitalization:
      lookup(capitalizations, autoCapitalize?.toLowerCase()) ??
      (literal ? 'never' : undefined),
    autocorrectionDisabled: autoCorrect
      ? autoCorrect.toLowerCase() === 'off'
      : literal || undefined,
    textContentType: lookup(contentTypes, autocomplete),
  }
}
