import { mkdtemp, rm } from 'node:fs/promises'
import { connect } from 'node:net'
import { tmpdir } from 'node:os'
import { join, resolve } from 'node:path'
import { framePerformance } from '../../../one-v3/src/testing/performance'
import {
  appleRole,
  command,
  cpuTimeMs,
  record,
  string,
  waitForWindow,
  whenSettled,
} from './transport'
import type { OpenOptions } from '../../../one-v3/src/testing/types'
import type { NativeApp, NativeOptions, TestNode } from './transport'

const accessibilityTool = String.raw`
import AppKit
import ApplicationServices

func fail(_ message: String) -> Never {
  FileHandle.standardError.write(Data((message + "\n").utf8))
  exit(1)
}
guard AXIsProcessTrusted() else { fail("macOS Accessibility permission is required for this terminal") }
let args = CommandLine.arguments
if args.count == 2 && args[1] == "preflight" { exit(0) }
guard args.count > 2, let pid = Int32(args[1]), pid > 0
else { fail("invalid app process ID") }

func attribute(_ node: AXUIElement, _ name: String) -> CFTypeRef? {
  var value: CFTypeRef?
  return AXUIElementCopyAttributeValue(node, name as CFString, &value) == .success ? value : nil
}

func frame(_ element: AXUIElement) -> CGRect {
  var position = CGPoint.zero
  var size = CGSize.zero
  if let point = attribute(element, kAXPositionAttribute), CFGetTypeID(point) == AXValueGetTypeID() {
    AXValueGetValue(point as! AXValue, .cgPoint, &position)
  }
  if let bounds = attribute(element, kAXSizeAttribute), CFGetTypeID(bounds) == AXValueGetTypeID() {
    AXValueGetValue(bounds as! AXValue, .cgSize, &size)
  }
  return CGRect(origin: position, size: size)
}

func title(_ node: AXUIElement) -> String {
  (attribute(node, kAXTitleAttribute) as? String) ?? (attribute(node, kAXDescriptionAttribute) as? String) ?? ""
}

func button(_ node: AXUIElement, named name: String, depth: Int = 0) -> AXUIElement? {
  if depth > 64 { return nil }
  if (attribute(node, kAXRoleAttribute) as? String) == kAXButtonRole && title(node) == name { return node }
  let children = attribute(node, kAXChildrenAttribute) as? [AXUIElement] ?? []
  for child in children {
    if let match = button(child, named: name, depth: depth + 1) { return match }
  }
  return nil
}

func nodes(_ element: AXUIElement, _ depth: Int, _ output: inout [[String: Any]]) {
  if depth > 64 || output.count >= 20_000 { return }
  let name = title(element)
  let value = (attribute(element, kAXValueAttribute) as? String) ?? ""
  let id = (attribute(element, kAXIdentifierAttribute) as? String) ?? ""
  let role = (attribute(element, kAXRoleAttribute) as? String) ?? ""
  var bounds = frame(element)
  // a text area is as tall as its text, and a tap needs the part its scroll area shows
  if role == kAXTextAreaRole, let parent = attribute(element, kAXParentAttribute) {
    let shown = bounds.intersection(frame(parent as! AXUIElement))
    if !shown.isEmpty { bounds = shown }
  }
  if !role.isEmpty {
    output.append([
      "role": role, "name": name.isEmpty ? value : name, "text": value.isEmpty ? name : value,
      "id": id, "x": bounds.minX, "y": bounds.minY, "width": bounds.width, "height": bounds.height
    ])
  }
  let children = attribute(element, kAXChildrenAttribute) as? [AXUIElement] ?? []
  for child in children { nodes(child, depth + 1, &output) }
}

func postKey(_ code: CGKeyCode, flags: CGEventFlags = [], text: String = "") {
  for down in [true, false] {
    guard let event = CGEvent(keyboardEventSource: nil, virtualKey: code, keyDown: down)
    else { fail("could not create keyboard event") }
    event.flags = flags
    if !text.isEmpty {
      Array(text.utf16).withUnsafeBufferPointer {
        event.keyboardSetUnicodeString(stringLength: $0.count, unicodeString: $0.baseAddress)
      }
    }
    event.postToPid(pid)
  }
}

// events still on their way are lost when this process exits
func waitForDelivery() {
  let refresh = NSScreen.screens.map(\.maximumFramesPerSecond).filter { $0 > 0 }.min() ?? 60
  Thread.sleep(forTimeInterval: 2 / Double(refresh))
}

func activateApp() {
  guard let app = NSRunningApplication(processIdentifier: pid), app.isActive || app.activate()
  else { fail("could not activate the app process") }
}

switch args[2] {
case "activate":
  activateApp()
case "tree":
  let root = AXUIElementCreateApplication(pid)
  var tree: [[String: Any]] = []
  for window in attribute(root, kAXWindowsAttribute) as? [AXUIElement] ?? [] {
    nodes(window, 0, &tree)
  }
  FileHandle.standardOutput.write(try JSONSerialization.data(withJSONObject: tree))
case "press":
  guard args.count == 4, let match = button(AXUIElementCreateApplication(pid), named: args[3])
  else { fail("could not find the named button in the app") }
  guard AXUIElementPerformAction(match, kAXPressAction as CFString) == .success
  else { fail("the button did not accept the accessibility press") }
case "tap":
  guard args.count == 5, let x = Double(args[3]), let y = Double(args[4])
  else { fail("missing tap point") }
  let point = CGPoint(x: x, y: y)
  let root = AXUIElementCreateApplication(pid)
  let appWindows = attribute(root, kAXWindowsAttribute) as? [AXUIElement] ?? []
  guard let window = appWindows.first(where: { frame($0).contains(point) })
  else { fail("the tap point is outside the app's windows") }
  activateApp()
  AXUIElementPerformAction(window, kAXRaiseAction as CFString)
  let deadline = Date().addingTimeInterval(2)
  while true {
    let windows = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]] ?? []
    let hit = windows.first { window in
      guard (window[kCGWindowLayer as String] as? Int) == 0,
        let bounds = window[kCGWindowBounds as String] as? [String: Any],
        let rect = CGRect(dictionaryRepresentation: bounds as CFDictionary) else { return false }
      return rect.contains(point)
    }
    if hit?[kCGWindowOwnerPID as String] as? Int32 == pid { break }
    guard Date() < deadline else { fail("the tap point is covered by another application") }
    Thread.sleep(forTimeInterval: 1 / 60)
  }
  let source = CGEventSource(stateID: .hidSystemState)
  for type in [CGEventType.leftMouseDown, .leftMouseUp] {
    guard let event = CGEvent(mouseEventSource: source, mouseType: type, mouseCursorPosition: point, mouseButton: .left)
    else { fail("could not create mouse event") }
    event.setIntegerValueField(.mouseEventClickState, value: 1)
    event.post(tap: .cgSessionEventTap)
  }
  waitForDelivery()
case "fill":
  postKey(0, flags: .maskCommand)
  postKey(51)
  if args.count == 4 && !args[3].isEmpty { postKey(0, text: args[3]) }
  waitForDelivery()
default:
  fail("unknown accessibility operation")
}
`

// one line to the app's test socket, and its answer
async function ask(unix: string, line: string) {
  const socket = connect(unix)
  try {
    socket.setTimeout(5000, () =>
      socket.destroy(new Error('The macOS app is not answering')),
    )
    socket.write(line + '\n')
    let answer = ''
    for await (const chunk of socket.setEncoding('utf8')) {
      answer += chunk
      if (answer.endsWith('\n')) return answer.trim()
    }
    throw new Error('The macOS app closed its test socket')
  } finally {
    socket.destroy()
  }
}

function macosNodes(value: unknown): TestNode[] {
  if (!Array.isArray(value))
    throw new Error('macOS returned an invalid accessibility tree')
  return value.map((item: unknown) => {
    if (!record(item)) throw new Error('macOS returned an invalid accessibility node')
    const { x, y, width, height } = item
    if (
      typeof x !== 'number' ||
      typeof y !== 'number' ||
      typeof width !== 'number' ||
      typeof height !== 'number'
    )
      throw new Error('macOS returned invalid accessibility bounds')
    return {
      id: string(item.id),
      role: appleRole(string(item.role)),
      name: string(item.name),
      text: string(item.text),
      content: string(item.content),
      x,
      y,
      width,
      height,
    }
  })
}

export async function macosTestCommand(bundle: string, bundleId?: string) {
  const plist = join(bundle, 'Contents/Info.plist')
  const executable = await command('plutil', [
    '-extract',
    'CFBundleExecutable',
    'raw',
    plist,
  ])
  if (!executable || executable.includes('/'))
    throw new Error('Invalid macOS app executable')
  if (bundleId) {
    const id = await command('plutil', ['-extract', 'CFBundleIdentifier', 'raw', plist])
    if (id !== bundleId) throw new Error('--bundle-id does not match the macOS app')
  }
  // test runs terminate the app between launches. a restore prompt blocks the first frame.
  return [
    join(bundle, 'Contents/MacOS', executable),
    '-ApplePersistenceIgnoreState',
    'YES',
  ]
}

export async function macosTarget(config: NativeOptions, environment = process.env) {
  if (!config.app) throw new Error('The macOS target requires --app <application bundle>')
  const bundle = resolve(config.app)
  const launch = await macosTestCommand(bundle, config.bundleId)
  const directory = await mkdtemp(join(tmpdir(), 'one-test-macos-'))
  const cleanup = () => rm(directory, { recursive: true, force: true })
  const tool = join(directory, 'accessibility')
  const source = join(directory, 'accessibility.swift')
  try {
    await Bun.write(source, accessibilityTool)
    await command('xcrun', ['swiftc', source, '-o', tool])
    await command(tool, ['preflight'])
  } catch (error) {
    await cleanup()
    throw error
  }
  const snapshot = async (pid: number) =>
    macosNodes(JSON.parse(await command(tool, [String(pid), 'tree'])))
  return {
    close: cleanup,
    snapshot,
    async open(
      options: OpenOptions,
    ): Promise<NativeApp & { pid: number; press(name: string): Promise<void> }> {
      const path = options.path ?? '/'
      if (path !== '/' && !config.scheme) throw new Error('Native paths require --scheme')
      const frameFile = join(directory, 'frames')
      const input = join(directory, 'input.sock')
      const env: NodeJS.ProcessEnv = { ...environment, ONE_TEST_INPUT: input }
      if (config.fps) {
        await Bun.write(frameFile, '')
        env.ONE_TEST_FRAMES = frameFile
      }
      if (options.appearance) env.ONE_TEST_APPEARANCE = options.appearance
      const app = Bun.spawn(launch, {
        env,
        stdout: 'ignore',
        stderr: 'inherit',
        windowsHide: true,
      })
      const run = (...args: string[]) => command(tool, [String(app.pid), ...args])
      const close = async () => {
        if (app.exitCode === null) app.kill()
        await app.exited
      }
      try {
        await waitForWindow(() => snapshot(app.pid), `macOS app PID ${app.pid}`)
        // the accessibility tree leaves out plain elements, which a test may still ask for by test id
        const appSnapshot = async () => {
          const [nodes, answer] = await Promise.all([
            snapshot(app.pid),
            ask(input, 'identified'),
          ])
          const exposed = new Set(nodes.map((node) => node.id))
          return [
            ...nodes,
            ...macosNodes(JSON.parse(answer)).filter((node) => !exposed.has(node.id)),
          ]
        }
        await run('activate')
        if (path !== '/')
          await command('open', ['-a', bundle, `${config.scheme}://${path}`])
        const started = performance.now()
        const startCpu = config.fps ? await cpuTimeMs(app.pid) : 0
        const tap = async (node: TestNode) => {
          await run(
            'tap',
            String(node.x + node.width / 2),
            String(node.y + node.height / 2),
          )
        }
        return {
          pid: app.pid,
          snapshot: appSnapshot,
          tap,
          settle: (timeoutMs) => whenSettled(() => ask(input, 'unsettled'), timeoutMs),
          async screenshot(file) {
            const answer = await ask(input, `screenshot ${file}`)
            if (answer !== 'ok') throw new Error(`macOS screenshot failed: ${answer}`)
          },
          async press(name) {
            await run('press', name)
          },
          close,
          async fill(node, text) {
            await tap(node)
            await run('fill', text)
          },
          performance: config.fps
            ? async () => {
                const elapsed = performance.now() - started
                const cpu = await cpuTimeMs(app.pid)
                const rows = (await Bun.file(frameFile).text())
                  .trim()
                  .split('\n')
                  .map((line) => line.split(' ').map(Number))
                const intervals = rows
                  .slice(1)
                  .map(([time], index) => time - rows[index][0])
                const rates = rows
                  .map(([, refresh]) => refresh)
                  .filter((refresh) => refresh > 0)
                  .sort((a, b) => a - b)
                return framePerformance(
                  intervals,
                  rates[Math.floor(rates.length / 2)],
                  cpu - startCpu,
                  elapsed,
                )
              }
            : undefined,
        }
      } catch (error) {
        await close()
        throw error
      }
    },
  }
}
