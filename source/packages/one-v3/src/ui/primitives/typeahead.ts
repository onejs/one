// typing a label's first letters moves to it, as native lists do. letters typed
// within `timeout` of each other build one search; repeating one letter cycles
// through the labels it starts unless a label starts with the repeat ("llama");
// a space inside a search is part of it, never a press.

export type Typeahead = {
  // the index of the label `key` leads to, or undefined. `labels` are the
  // enabled items in order and `current` the highlighted one (-1 for none).
  match: (
    key: string,
    time: number,
    labels: string[],
    current: number,
  ) => number | undefined
  // whether a key at `time` continues a search, so Space must not press
  typing: (time: number) => boolean
  reset: () => void
}

export function isTypeaheadKey(event: {
  key: string
  ctrlKey: boolean
  metaKey: boolean
  altKey: boolean
}) {
  return event.key.length === 1 && !event.ctrlKey && !event.metaKey && !event.altKey
}

export function createTypeahead(timeout = 750): Typeahead {
  let text = ''
  let at = -Infinity
  const typing = (time: number) => text !== '' && time - at < timeout
  return {
    typing,
    reset: () => {
      text = ''
    },
    match: (key, time, labels, current) => {
      if (key === ' ' && !typing(time)) return undefined
      text = (typing(time) ? text : '') + key.toLocaleLowerCase()
      at = time
      const lower = labels.map((label) => label.trim().toLocaleLowerCase())
      const repeat =
        text.length > 1 &&
        [...text].every((letter) => letter === text[0]) &&
        !lower.some((label) => label.startsWith(text))
      const search = repeat ? text[0] : text
      // a longer search may still match the current label; a new letter moves on
      const start = repeat || text.length === 1 ? current + 1 : Math.max(current, 0)
      for (let step = 0; step < lower.length; step++) {
        const index = (start + step) % lower.length
        if (lower[index].startsWith(search)) return index
      }
      return undefined
    },
  }
}
