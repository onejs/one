import{mkdtemp as G,rm as D}from"node:fs/promises";import{tmpdir as N}from"node:os";import{join as c,resolve as P}from"node:path";import{framePerformance as U}from"../../../one/src/testing/performance.js";import{appleRole as F,command as p,cpuTimeMs as k,record as _,string as w,waitForWindow as R}from"./transport.js";var V=String.raw`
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
  let bounds = frame(element)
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
  let refresh = NSScreen.screens.map(\.maximumFramesPerSecond).filter { $0 > 0 }.min() ?? 60
  Thread.sleep(forTimeInterval: 2 / Double(refresh))
case "fill":
  postKey(0, flags: .maskCommand)
  postKey(51)
  if args.count == 4 && !args[3].isEmpty { postKey(0, text: args[3]) }
default:
  fail("unknown accessibility operation")
}
`;function W(e){if(!Array.isArray(e))throw new Error("macOS returned an invalid accessibility tree");return e.map(t=>{if(!_(t))throw new Error("macOS returned an invalid accessibility node");let{x:a,y:o,width:s,height:d}=t;if(typeof a!="number"||typeof o!="number"||typeof s!="number"||typeof d!="number")throw new Error("macOS returned invalid accessibility bounds");return{id:w(t.id),role:F(w(t.role)),name:w(t.name),text:w(t.text),x:a,y:o,width:s,height:d}})}async function z(e,t){let a=c(e,"Contents/Info.plist"),o=await p("plutil",["-extract","CFBundleExecutable","raw",a]);if(!o||o.includes("/"))throw new Error("Invalid macOS app executable");if(t&&await p("plutil",["-extract","CFBundleIdentifier","raw",a])!==t)throw new Error("--bundle-id does not match the macOS app");return[c(e,"Contents/MacOS",o),"-ApplePersistenceIgnoreState","YES"]}async function q(e,t=process.env){if(!e.app)throw new Error("The macOS target requires --app <application bundle>");let a=P(e.app),o=await z(a,e.bundleId),s=await G(c(N(),"one-test-macos-")),d=()=>D(s,{recursive:!0,force:!0}),m=c(s,"accessibility"),v=c(s,"accessibility.swift");try{await Bun.write(v,V),await p("xcrun",["swiftc",v,"-o",m]),await p(m,["preflight"])}catch(l){throw await d(),l}let E=async l=>W(JSON.parse(await p(m,[String(l),"tree"])));return{close:d,snapshot:E,async open(l){let h=l.path??"/";if(h!=="/"&&!e.scheme)throw new Error("Native paths require --scheme");let g=c(s,"frames"),A={...t};e.fps&&(await Bun.write(g,""),A.ONE_TEST_FRAMES=g),l.appearance&&(A.ONE_TEST_APPEARANCE=l.appearance);let i=Bun.spawn(o,{env:A,stdout:"ignore",stderr:"inherit",windowsHide:!0}),f=(...u)=>p(m,[String(i.pid),...u]),C=async()=>{i.exitCode===null&&i.kill(),await i.exited};try{let u=()=>E(i.pid);await R(u,`macOS app PID ${i.pid}`),await f("activate"),h!=="/"&&await p("open",["-a",a,`${e.scheme}://${h}`]);let T=performance.now(),x=e.fps?await k(i.pid):0,I=async n=>{await f("tap",String(n.x+n.width/2),String(n.y+n.height/2))};return{pid:i.pid,snapshot:u,tap:I,async press(n){await f("press",n)},close:C,async fill(n,y){await I(n),await f("fill",y)},performance:e.fps?async()=>{let n=performance.now()-T,y=await k(i.pid),b=(await Bun.file(g).text()).trim().split(`
`).map(r=>r.split(" ").map(Number)),O=b.slice(1).map(([r],S)=>r-b[S][0]),X=b.map(([,r])=>r).filter(r=>r>0).sort((r,S)=>r-S);return U(O,X[Math.floor(X.length/2)],y-x,n)}:void 0}}catch(u){throw await C(),u}}}}export{q as macosTarget,z as macosTestCommand};
