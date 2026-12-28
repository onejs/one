import{mkdtemp as D,rm as U}from"node:fs/promises";import{connect as F}from"node:net";import{tmpdir as _}from"node:os";import{join as c,resolve as R}from"node:path";import{framePerformance as W}from"../../../one/src/testing/performance.js";import{appleRole as V,command as u,cpuTimeMs as x,record as z,string as h,waitForWindow as B,whenSettled as $}from"./transport.js";var K=String.raw`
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
`;async function I(t,n){let i=F(t);try{i.setTimeout(5e3,()=>i.destroy(new Error("The macOS app is not answering"))),i.write(n+`
`);let r="";for await(let a of i.setEncoding("utf8"))if(r+=a,r.endsWith(`
`))return r.trim();throw new Error("The macOS app closed its test socket")}finally{i.destroy()}}function N(t){if(!Array.isArray(t))throw new Error("macOS returned an invalid accessibility tree");return t.map(n=>{if(!z(n))throw new Error("macOS returned an invalid accessibility node");let{x:i,y:r,width:a,height:d}=n;if(typeof i!="number"||typeof r!="number"||typeof a!="number"||typeof d!="number")throw new Error("macOS returned invalid accessibility bounds");return{id:h(n.id),role:V(h(n.role)),name:h(n.name),text:h(n.text),content:h(n.content),x:i,y:r,width:a,height:d}})}async function M(t,n){let i=c(t,"Contents/Info.plist"),r=await u("plutil",["-extract","CFBundleExecutable","raw",i]);if(!r||r.includes("/"))throw new Error("Invalid macOS app executable");if(n&&await u("plutil",["-extract","CFBundleIdentifier","raw",i])!==n)throw new Error("--bundle-id does not match the macOS app");return[c(t,"Contents/MacOS",r),"-ApplePersistenceIgnoreState","YES"]}async function Q(t,n=process.env){if(!t.app)throw new Error("The macOS target requires --app <application bundle>");let i=R(t.app),r=await M(i,t.bundleId),a=await D(c(_(),"one-test-macos-")),d=()=>U(a,{recursive:!0,force:!0}),g=c(a,"accessibility"),X=c(a,"accessibility.swift");try{await Bun.write(X,K),await u("xcrun",["swiftc",X,"-o",g]),await u(g,["preflight"])}catch(p){throw await d(),p}let b=async p=>N(JSON.parse(await u(g,[String(p),"tree"])));return{close:d,snapshot:b,async open(p){let S=p.path??"/";if(S!=="/"&&!t.scheme)throw new Error("Native paths require --scheme");let v=c(a,"frames"),y=c(a,"input.sock"),E={...n,ONE_TEST_INPUT:y};t.fps&&(await Bun.write(v,""),E.ONE_TEST_FRAMES=v),p.appearance&&(E.ONE_TEST_APPEARANCE=p.appearance);let o=Bun.spawn(r,{env:E,stdout:"ignore",stderr:"inherit",windowsHide:!0}),A=(...m)=>u(g,[String(o.pid),...m]),k=async()=>{o.exitCode===null&&o.kill(),await o.exited};try{await B(()=>b(o.pid),`macOS app PID ${o.pid}`);let m=async()=>{let[e,l]=await Promise.all([b(o.pid),I(y,"identified")]),f=new Set(e.map(w=>w.id));return[...e,...N(JSON.parse(l)).filter(w=>!f.has(w.id))]};await A("activate"),S!=="/"&&await u("open",["-a",i,`${t.scheme}://${S}`]);let G=performance.now(),P=t.fps?await x(o.pid):0,T=async e=>{await A("tap",String(e.x+e.width/2),String(e.y+e.height/2))};return{pid:o.pid,snapshot:m,tap:T,settle:e=>$(()=>I(y,"unsettled"),e),async screenshot(e){let l=await I(y,`screenshot ${e}`);if(l!=="ok")throw new Error(`macOS screenshot failed: ${l}`)},async press(e){await A("press",e)},close:k,async fill(e,l){await T(e),await A("fill",l)},performance:t.fps?async()=>{let e=performance.now()-G,l=await x(o.pid),f=(await Bun.file(v).text()).trim().split(`
`).map(s=>s.split(" ").map(Number)),w=f.slice(1).map(([s],C)=>s-f[C][0]),O=f.map(([,s])=>s).filter(s=>s>0).sort((s,C)=>s-C);return W(w,O[Math.floor(O.length/2)],l-P,e)}:void 0}}catch(m){throw await k(),m}}}}export{Q as macosTarget,M as macosTestCommand};
