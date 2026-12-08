---
title: Zoom Transitions
description: A screen or presentation that grows out of the view that opened it
---

`One.Zoom.Source` marks the view a screen grows out of and shrinks back into.
Open a screen from it with `<Link zoom={id}>` or `router.push(href, { zoom: id })`,
or open content in place with `One.Zoom.Presentation`. On iOS 18 and newer the
push is UIKit's native zoom transition; on web One draws the zoom itself.

Use it in media and card flows where the detail should grow out of its
thumbnail.

## Usage

```tsx fileName=app/photos/index.tsx
import { Link, One } from 'one'

export default function Photos() {
  return (
    <One.Zoom.Source id="photo-1">
      <Link href="/photos/1" zoom="photo-1">
        <img src="/photo-1.jpg" style={{ width: 120, height: 120 }} />
      </Link>
    </One.Zoom.Source>
  )
}
```

The source adds no box of its own: its one child element is the view the zoom grows out of, so the child keeps its own layout.

## In place

`One.Zoom.Presentation` opens content over the current screen from a source,
without navigating, and stays mounted until the closing zoom lands.

```tsx fileName=components/PhotoCard.tsx
import { useState } from 'react'
import { One } from 'one'

export function PhotoCard() {
  const [open, setOpen] = useState(false)
  return (
    <>
      <One.Zoom.Source id="card">
        <button onClick={() => setOpen(true)}>Open</button>
      </One.Zoom.Source>
      <One.Zoom.Presentation source="card" open={open}>
        <div onClick={() => setOpen(false)}>Detail</div>
      </One.Zoom.Presentation>
    </>
  )
}
```

<PropsTable
  title="Zoom.Source"
  data={[
    { "name": "id", "required": true, "type": "string", "description": "Names the source a Link, push or Presentation opens from." },
    { "name": "children", "type": "ReactNode", "description": "The view the zoom grows out of." }
  ]}
/>

<PropsTable
  title="Zoom.Presentation"
  data={[
    { "name": "source", "required": true, "type": "string", "description": "The Zoom.Source id the content grows out of." },
    { "name": "open", "required": true, "type": "boolean", "description": "Opens the content, or shrinks it back into the source." },
    { "name": "children", "required": true, "type": "ReactNode", "description": "The content shown over the screen." }
  ]}
/>
