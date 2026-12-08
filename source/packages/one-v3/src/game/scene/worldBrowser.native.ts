export async function prepareBrowserWorld(): Promise<never> {
  throw new Error('one/game needs a native world renderer')
}

export function startBrowserScene(): never {
  throw new Error('one/game needs a native world renderer')
}
