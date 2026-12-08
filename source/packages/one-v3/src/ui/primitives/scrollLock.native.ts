// a native host presents a modal dialog or popup in its own window, so the page
// behind it has nothing to lock
export function useScrollLock(_active: boolean) {}

export function lockPage() {
  return () => {}
}
