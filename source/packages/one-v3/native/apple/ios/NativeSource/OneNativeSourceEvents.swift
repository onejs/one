import Foundation

// the swift entry point generated native-source glue posts events through.
// on Apple platforms the bridge is Objective-C so the classic module registry sees it;
// under Peach (wasm) events queue for the Peach host's peach_one_poll_events drain.
@MainActor public enum OneNativeSourceEmitter {
  #if arch(wasm32) || arch(wasm64)
  private struct Event: Encodable { let channel: String; let args: String }
  private static var pendingEvents: [Event] = []
  private static var output: [UInt8] = []

  @MainActor public static func send(_ channel: String, _ argsJson: String) {
    pendingEvents.append(Event(channel: channel, args: argsJson))
  }

  @MainActor static func pollEvents() -> UnsafeMutablePointer<UInt8>? {
    let events = pendingEvents
    pendingEvents = []
    let bytes = (try? JSONEncoder().encode(events)) ?? Data("[]".utf8)
    let count = UInt32(bytes.count)
    output = [
      UInt8(count & 0xff),
      UInt8((count >> 8) & 0xff),
      UInt8((count >> 16) & 0xff),
      UInt8((count >> 24) & 0xff),
    ] + Array(bytes)
    return output.withUnsafeMutableBufferPointer { $0.baseAddress }
  }
  #else
  @MainActor public static func send(_ channel: String, _ argsJson: String) {
    OneNativeSourceSendEvent(channel, argsJson)
  }
  #endif
}

#if arch(wasm32) || arch(wasm64)
@_expose(wasm, "peach_one_poll_events")
@_cdecl("peach_one_poll_events")
@MainActor public func peach_one_poll_events() -> UnsafeMutablePointer<UInt8>? {
  OneNativeSourceEmitter.pollEvents()
}
#endif
