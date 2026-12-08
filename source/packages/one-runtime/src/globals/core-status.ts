export const PeachStatus = {
  ok: 0,
  invalid: 1,
  staleHandle: 2,
  noMemory: 3,
  schema: 4,
  state: 5,
  host: 6,
} as const
export type PeachStatus = (typeof PeachStatus)[keyof typeof PeachStatus]

export class PeachError extends Error {
  constructor(
    readonly status: PeachStatus,
    message: string,
  ) {
    super(message)
  }
}

export function statusOf(code: number): PeachStatus {
  return (
    Object.values(PeachStatus).find((status) => status === code) ?? PeachStatus.invalid
  )
}

// the member of a code table a number read from the core names
export function codeOf<T extends Record<string, number>>(table: T, code: number) {
  return Object.values(table).find((value): value is T[keyof T] => value === code)
}
