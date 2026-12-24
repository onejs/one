import { One, Stack } from 'one'

export default function Layout() {
  return (
    <html lang="en">
      <head>
        <meta charSet="utf-8" />
        <meta
          name="viewport"
          content="width=device-width, initial-scale=1, viewport-fit=cover"
        />
        <title>{One.AppInfo.name}</title>
        <meta name="theme-color" content="#070c1a" />
        <style>{'html, body { margin: 0; background: #070c1a; }'}</style>
      </head>
      <body>
        <Stack screenOptions={{ headerShown: false }} />
      </body>
    </html>
  )
}
