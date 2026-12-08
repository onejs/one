import Foundation
import NitroModules
import AppKit

final class HybridOneScreenCapture: HybridOneScreenCaptureSpec {
  private var stateListeners: [UUID: (ScreenCaptureState) -> Void] = [:]
  private var screenshotListeners: [UUID: (Double) -> Void] = [:]
  private var preventionActive = false
  private var keyWindowObserver: NSObjectProtocol?

  deinit {
    if let keyWindowObserver { NotificationCenter.default.removeObserver(keyWindowObserver) }
    if preventionActive {
      DispatchQueue.main.async {
        for window in NSApplication.shared.windows {
          window.sharingType = .readOnly
        }
      }
    }
  }

  func getState() throws -> Promise<ScreenCaptureState> {
    let promise = Promise<ScreenCaptureState>()
    DispatchQueue.main.async {
      guard self.currentWindow() != nil else {
        promise.reject(withError: oneNativeError(
          "E_SCREEN_CAPTURE_SCENE", "ScreenCapture.getState: no active window"))
        return
      }
      promise.resolve(withResult: .unspecified)
    }
    return promise
  }

  func captureWindow() throws -> Promise<ScreenCaptureResult> {
    let promise = Promise<ScreenCaptureResult>()
    DispatchQueue.main.async {
      guard let window = self.currentWindow(), let view = window.contentView else {
        promise.reject(withError: oneNativeError(
          "E_SCREEN_CAPTURE_SCENE", "ScreenCapture.captureWindow: no active app window"))
        return
      }
      Self.capture(view, operation: "captureWindow", promise: promise)
    }
    return promise
  }

  func captureView(viewTag: Double) throws -> Promise<ScreenCaptureResult> {
    let promise = Promise<ScreenCaptureResult>()
    DispatchQueue.main.async {
      guard viewTag.isFinite, viewTag >= 1, viewTag <= Double(Int32.max),
        viewTag.rounded(.towardZero) == viewTag else {
        promise.reject(withError: oneNativeError(
          "E_SCREEN_CAPTURE_INPUT", "ScreenCapture.captureView: view tag must be a positive 32-bit integer"))
        return
      }
      guard let window = self.currentWindow(), let root = window.contentView else {
        promise.reject(withError: oneNativeError(
          "E_SCREEN_CAPTURE_SCENE", "ScreenCapture.captureView: no active app window"))
        return
      }
      guard let view = root.viewWithTag(Int(viewTag)) else {
        promise.reject(withError: oneNativeError(
          "E_SCREEN_CAPTURE_VIEW", "ScreenCapture.captureView: mounted view tag was not found in the app window"))
        return
      }
      Self.capture(view, operation: "captureView", promise: promise)
    }
    return promise
  }

  func addStateListener(onChange: @escaping (ScreenCaptureState) -> Void) throws -> () -> Void {
    let id = UUID()
    DispatchQueue.main.async { self.stateListeners[id] = onChange }
    return { [weak self] in
      DispatchQueue.main.async { self?.stateListeners.removeValue(forKey: id) }
    }
  }

  func addScreenshotListener(onScreenshot: @escaping (Double) -> Void) throws -> () -> Void {
    let id = UUID()
    DispatchQueue.main.async { self.screenshotListeners[id] = onScreenshot }
    return { [weak self] in
      DispatchQueue.main.async { self?.screenshotListeners.removeValue(forKey: id) }
    }
  }

  func prevent() throws -> Promise<Void> {
    let promise = Promise<Void>()
    DispatchQueue.main.async { [weak self] in
      guard let self else { return }
      guard let window = self.currentWindow() else {
        promise.reject(withError: oneNativeError(
          "E_SCREEN_CAPTURE_SCENE", "ScreenCapture.prevent: no active app window"))
        return
      }
      window.sharingType = .none
      self.preventionActive = true
      if self.keyWindowObserver == nil {
        self.keyWindowObserver = NotificationCenter.default.addObserver(
          forName: NSWindow.didBecomeKeyNotification, object: nil, queue: .main
        ) { [weak self] notification in
          guard let self, self.preventionActive else { return }
          if let keyWindow = notification.object as? NSWindow {
            keyWindow.sharingType = .none
          }
        }
      }
      promise.resolve(withResult: ())
    }
    return promise
  }

  func allow() throws -> Promise<Void> {
    let promise = Promise<Void>()
    DispatchQueue.main.async {
      self.preventionActive = false
      if let keyWindowObserver = self.keyWindowObserver {
        NotificationCenter.default.removeObserver(keyWindowObserver)
        self.keyWindowObserver = nil
      }
      for window in NSApplication.shared.windows {
        window.sharingType = .readOnly
      }
      promise.resolve(withResult: ())
    }
    return promise
  }

  func isPrevented() throws -> Promise<Bool> {
    let promise = Promise<Bool>()
    DispatchQueue.main.async { promise.resolve(withResult: self.preventionActive) }
    return promise
  }

  @MainActor private func currentWindow() -> NSWindow? {
    NSApplication.shared.keyWindow ??
      NSApplication.shared.mainWindow ??
      NSApplication.shared.windows.first(where: { $0.isVisible }) ??
      NSApplication.shared.windows.first
  }

  @MainActor private static func capture(
    _ view: NSView, operation: String, promise: Promise<ScreenCaptureResult>
  ) {
    guard !view.bounds.isEmpty else {
      promise.reject(withError: oneNativeError(
        "E_SCREEN_CAPTURE_RENDER", "ScreenCapture.\(operation): view has no drawable area"))
      return
    }
    guard let rep = view.bitmapImageRepForCachingDisplay(in: view.bounds) else {
      promise.reject(withError: oneNativeError(
        "E_SCREEN_CAPTURE_RENDER", "ScreenCapture.\(operation): view could not be rendered"))
      return
    }
    view.cacheDisplay(in: view.bounds, to: rep)
    guard let data = rep.representation(using: .png, properties: [:]) else {
      promise.reject(withError: oneNativeError(
        "E_SCREEN_CAPTURE_ENCODE", "ScreenCapture.\(operation): PNG encoding failed"))
      return
    }
    let width = Double(rep.pixelsWide)
    let height = Double(rep.pixelsHigh)
    Task.detached(priority: .userInitiated) {
      let folder = FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("OneScreenCapture", isDirectory: true)
      let destination = folder.appendingPathComponent(UUID().uuidString).appendingPathExtension("png")
      do {
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        try data.write(to: destination, options: .atomic)
        promise.resolve(withResult: ScreenCaptureResult(
          uri: destination.absoluteString, width: width, height: height, size: Double(data.count)))
      } catch {
        try? FileManager.default.removeItem(at: destination)
        promise.reject(withError: oneNativeError(
          "E_SCREEN_CAPTURE_FILE", "ScreenCapture.\(operation): PNG file could not be saved"))
      }
    }
  }
}
