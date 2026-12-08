const LIMIT = 20
const recent: { message: string; at: string }[] = []
let installed = false

function describe(value: unknown) {
  return value instanceof Error
    ? `${value.message}\n${value.stack ?? ''}`.trim()
    : String(value)
}

export function recordDevError(...values: unknown[]) {
  const message = values.map(describe).join(' ')
  recent.push({ message: message.slice(0, 2000), at: new Date().toISOString() })
  if (recent.length > LIMIT) recent.splice(0, recent.length - LIMIT)
}

// keeps the last console errors for feedback reports while the dev menu is on
export function watchDevErrors() {
  if (installed) return
  installed = true
  const original = console.error
  console.error = (...values: unknown[]) => {
    recordDevError(...values)
    original.apply(console, values)
  }
}

export function recentDevErrors() {
  return recent.slice()
}
