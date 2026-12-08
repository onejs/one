import{mkdtemp as D,rm as N}from"node:fs/promises";import{tmpdir as P}from"node:os";import{join as c,resolve as U}from"node:path";import{framePerformance as F}from"../../../one/src/testing/performance.js";import{appleRole as _,command as s,cpuTimeMs as T,record as R,string as w,waitForWindow as V}from"./transport.js";var W=String.raw`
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
`;function z(e){if(!Array.isArray(e))throw new Error("macOS returned an invalid accessibility tree");return e.map(r=>{if(!R(r))throw new Error("macOS returned an invalid accessibility node");let{x:l,y:d,width:p,height:o}=r;if(typeof l!="number"||typeof d!="number"||typeof p!="number"||typeof o!="number")throw new Error("macOS returned invalid accessibility bounds");return{id:w(r.id),role:_(w(r.role)),name:w(r.name),text:w(r.text),x:l,y:d,width:p,height:o}})}async function q(e,r=process.env){if(!e.app)throw new Error("The macOS target requires --app <application bundle>");let l=U(e.app),d=c(l,"Contents/Info.plist"),p=await s("plutil",["-extract","CFBundleExecutable","raw",d]);if(!p||p.includes("/"))throw new Error("Invalid macOS app executable");if(e.bundleId&&await s("plutil",["-extract","CFBundleIdentifier","raw",d])!==e.bundleId)throw new Error("--bundle-id does not match the macOS app");let o=await D(c(P(),"one-test-macos-")),v=()=>N(o,{recursive:!0,force:!0}),m=c(o,"accessibility"),E=c(o,"accessibility.swift");try{await Bun.write(E,W),await s("xcrun",["swiftc",E,"-o",m]),await s(m,["preflight"])}catch(a){throw await v(),a}let C=async a=>z(JSON.parse(await s(m,[String(a),"tree"])));return{close:v,snapshot:C,async open(a){let h=a.path??"/";if(h!=="/"&&!e.scheme)throw new Error("Native paths require --scheme");let A=c(o,"frames"),g={...r};e.fps&&(await Bun.write(A,""),g.ONE_TEST_FRAMES=A),a.appearance&&(g.ONE_TEST_APPEARANCE=a.appearance);let n=Bun.spawn([c(l,"Contents/MacOS",p)],{env:g,stdout:"ignore",stderr:"inherit"}),f=(...u)=>s(m,[String(n.pid),...u]),I=async()=>{n.exitCode===null&&n.kill(),await n.exited};try{let u=()=>C(n.pid);await V(u,`macOS app PID ${n.pid}`),await f("activate"),h!=="/"&&await s("open",["-a",l,`${e.scheme}://${h}`]);let x=performance.now(),O=e.fps?await T(n.pid):0,X=async t=>{await f("tap",String(t.x+t.width/2),String(t.y+t.height/2))};return{pid:n.pid,snapshot:u,tap:X,async press(t){await f("press",t)},close:I,async fill(t,b){await X(t),await f("fill",b)},performance:e.fps?async()=>{let t=performance.now()-x,b=await T(n.pid),y=(await Bun.file(A).text()).trim().split(`
`).map(i=>i.split(" ").map(Number)),G=y.slice(1).map(([i],S)=>i-y[S][0]),k=y.map(([,i])=>i).filter(i=>i>0).sort((i,S)=>i-S);return F(G,k[Math.floor(k.length/2)],b-O,t)}:void 0}}catch(u){throw await I(),u}}}}export{q as macosTarget};
