import { ident } from 'css-tree'

export function decodeIdentifier(value: string): string {
  return value.includes('\\') ? ident.decode(value) : value
}
