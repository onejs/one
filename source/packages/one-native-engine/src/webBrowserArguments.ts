// Chrome started elevated on Windows relaunches itself de-elevated and its first process exits,
// so --do-not-de-elevate keeps the browser in the process One started and owns
export function webBrowserArguments(
  profile: string,
  media: readonly string[],
): readonly string[] {
  return [
    '--headless',
    '--no-first-run',
    '--no-default-browser-check',
    '--disable-background-networking',
    '--password-store=basic',
    '--use-mock-keychain',
    '--mute-audio',
    '--do-not-de-elevate',
    ...media,
    '--remote-debugging-address=127.0.0.1',
    '--remote-debugging-port=0',
    '--user-data-dir=' + profile,
    'about:blank',
  ]
}
