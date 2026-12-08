declare global {
  var peachOpenLinuxLink: (href: string) => Promise<void>
}

export type DesktopEvents = {
  linuxMenuSelected: number
  linuxFilesDropped: string[]
  terminalInput: string
  terminalViewport: { cols: number; rows: number }
}

export type LinuxDesktopEvent = {
  [Name in keyof DesktopEvents]: [node: string, name: Name, value: DesktopEvents[Name]]
}[keyof DesktopEvents]

export type LinuxDesktopSubscriber = <Name extends keyof DesktopEvents>(
  node: number,
  name: Name,
  receive: (value: DesktopEvents[Name]) => void,
) => () => void
