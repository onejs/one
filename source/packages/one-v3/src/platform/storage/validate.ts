export function invalidKey(verb: string): never {
  throw new Error(`${verb}: key must be a non-empty string`)
}

export function invalidValue(verb: string): never {
  throw new Error(`${verb}: value must be a string`)
}
