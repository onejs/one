import { Head, Slot } from 'one'

export default function Layout() {
  return (
    <>
      <Head>
        <title>My One app</title>
      </Head>
      <Slot />
    </>
  )
}
