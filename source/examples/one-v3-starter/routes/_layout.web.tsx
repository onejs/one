import { Slot } from 'one'

export default function Layout() {
  return (
    <>
      <title>My One app</title>
      <meta name="viewport" content="width=device-width, initial-scale=1" />
      <Slot />
    </>
  )
}
