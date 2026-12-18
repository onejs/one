import { cloneElement, useState } from 'react'

export function list(count: number, reversed = false) {
  return (
    <ul>
      {Array.from({ length: count }, (_, index) => {
        const key = reversed ? count - index - 1 : index
        return <li key={key}>{key}</li>
      })}
    </ul>
  )
}

export function counterChain(depth: number) {
  let set = (update: (value: number) => number) => {
    void update
  }
  let renders = 0

  function Leaf() {
    const [value, update] = useState(0)
    set = update
    renders++
    return <li>{value}</li>
  }

  function Branch({ remaining }: { remaining: number }) {
    return remaining === 0 ? (
      <Leaf />
    ) : (
      <li>
        <Branch remaining={remaining - 1} />
      </li>
    )
  }

  return {
    element: <Branch remaining={depth} />,
    update: () => set((value) => value + 1),
    get renders() {
      return renders
    },
  }
}

export function sparseCounter(count: number) {
  const counter = counterChain(0)
  const middle = Math.floor(count / 2)
  return {
    element: (
      <ul>
        {Array.from({ length: count }, (_, key) =>
          key === middle ? (
            cloneElement(counter.element, { key })
          ) : (
            <li key={key}>{key}</li>
          ),
        )}
      </ul>
    ),
    update: counter.update,
    get renders() {
      return counter.renders
    },
  }
}
