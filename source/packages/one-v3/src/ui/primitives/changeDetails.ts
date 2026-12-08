// change callbacks carry why: a reason from the component's closed list, the
// source event when there is one, and cancel().
export type ChangeDetails<Reason extends string> = {
  reason: Reason
  event: Event | undefined
  cancel: () => void
  readonly canceled: boolean
}

export function changeDetails<Reason extends string>(
  reason: Reason,
  event?: Event,
): ChangeDetails<Reason> {
  let canceled = false
  return {
    reason,
    event,
    cancel: () => {
      canceled = true
    },
    get canceled() {
      return canceled
    },
  }
}
