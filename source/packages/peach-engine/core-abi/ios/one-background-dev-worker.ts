// the embedded engine needs an aot entry, while the dev server supplies its body.
addEventListener(
  'message',
  (event) => {
    if (!('data' in event) || typeof event.data !== 'string')
      throw new TypeError('expected the development worker source')
    new Function(event.data)()
  },
  { once: true },
)
