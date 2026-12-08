export type JSXEnvelopeNode =
  | string
  | number
  | null
  | ['h', string, Record<string, unknown>, ...JSXEnvelopeNode[]]
  | ['c', string, Record<string, unknown>, JSXEnvelopeNode?]
  | ['s', string, Record<string, unknown>, JSXEnvelopeNode?]
  | ['f', ...JSXEnvelopeNode[]]

export type JSXEnvelope = { __oneJSX: JSXEnvelopeNode }
