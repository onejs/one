import Foundation
import NitroModules

// pages open in Peach's browser window and sign-in in macOS's own web session, both shown by the
// process that owns the simulator window. all state is touched on the main queue only.
final class HybridMacOneBrowser: HybridOneBrowserSpec {
  private var page: Promise<BrowserResult>?
  private var auth: Promise<BrowserAuthResult>?

  func open(url: String, options: BrowserNativeOptions) throws -> Promise<BrowserResult> {
    guard let url = Self.url(url) else { return Self.rejected("Browser.open") }
    let promise = Promise<BrowserResult>()
    DispatchQueue.main.async {
      guard self.page == nil else { return promise.resolve(withResult: BrowserResult(type: .locked)) }
      self.page = promise
      PeachMacPresentPage(url) { [weak self] result, _ in
        guard let self, self.page === promise else { return }
        self.page = nil
        if result == "failed" {
          promise.reject(withError: oneNativeError(
            "E_BROWSER_START", "Browser.open: the page could not open."))
        } else {
          promise.resolve(withResult: BrowserResult(type: .cancel))
        }
      }
    }
    return promise
  }

  func dismiss() throws -> Promise<BrowserResult> {
    let promise = Promise<BrowserResult>()
    DispatchQueue.main.async {
      if let page = self.page {
        self.page = nil
        PeachMacDismiss(false)
        page.resolve(withResult: BrowserResult(type: .dismiss))
      }
      promise.resolve(withResult: BrowserResult(type: .dismiss))
    }
    return promise
  }

  func openAuthSession(url: String, redirectUrl: String?, options: BrowserNativeOptions) throws
    -> Promise<BrowserAuthResult>
  {
    guard let url = Self.url(url) else { return Self.rejected("Browser.openAuthSession") }
    let promise = Promise<BrowserAuthResult>()
    DispatchQueue.main.async {
      guard self.auth == nil else {
        return promise.resolve(withResult: BrowserAuthResult(type: .locked, url: nil))
      }
      self.auth = promise
      PeachMacPresentSignIn(url, redirectUrl, options.preferEphemeralSession == true) {
        [weak self] result, urls in
        guard let self, self.auth === promise else { return }
        self.auth = nil
        if result == "failed" {
          promise.reject(withError: oneNativeError(
            "E_BROWSER_START", "Browser.openAuthSession: the auth session could not start."))
        } else {
          promise.resolve(withResult: BrowserAuthResult(
            type: urls == nil ? .cancel : .success, url: urls?.first))
        }
      }
    }
    return promise
  }

  func dismissAuthSession() throws {
    DispatchQueue.main.async {
      guard let auth = self.auth else { return }
      self.auth = nil
      PeachMacDismiss(true)
      auth.resolve(withResult: BrowserAuthResult(type: .dismiss, url: nil))
    }
  }

  func warmup(browserPackage: String?) throws -> Promise<Bool> { Promise.resolved(withResult: false) }

  func mayLaunchUrl(url: String, browserPackage: String?) throws -> Promise<Bool> {
    Promise.resolved(withResult: false)
  }

  private static func url(_ value: String) -> URL? {
    guard let url = URL(string: value), ["http", "https"].contains(url.scheme?.lowercased()),
      url.host?.isEmpty == false
    else { return nil }
    return url
  }

  private static func rejected<T>(_ verb: String) -> Promise<T> {
    Promise.rejected(withError: oneNativeError("E_BROWSER_URL", "\(verb): requires an HTTP or HTTPS URL."))
  }
}
