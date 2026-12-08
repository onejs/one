globalThis.onmessage = ({ data }: MessageEvent<string>) => {
  globalThis.onmessage = null
  // the embedded engine needs an aot worker entry, while the dev server supplies its compiled body.
  new Function(data)()
}
