import UIKit

func oneNativePresentationWindow() -> UIWindow? {
  let bundle = Bundle.main
  guard bundle.bundleURL.pathExtension != "appex" else { return nil }
  let app = UIApplication.shared
  let scenes = app.connectedScenes.compactMap { $0 as? UIWindowScene }
  let scene = scenes.first { $0.activationState == .foregroundActive }
    ?? scenes.first { $0.activationState == .foregroundInactive }
  if let window = scene?.keyWindow { return window }
  let manifest = bundle.object(forInfoDictionaryKey: "UIApplicationSceneManifest") as? [String: Any]
  let configurations = manifest?["UISceneConfigurations"] as? [String: Any]
  if configurations?.isEmpty == false { return nil }
  return app.delegate?.window ?? nil
}

func oneNativePresentingViewController() -> UIViewController? {
  var presenter = oneNativePresentationWindow()?.rootViewController
  while let presented = presenter?.presentedViewController { presenter = presented }
  guard UIApplication.shared.applicationState == .active,
    let presenter, presenter.view.window != nil,
    !presenter.isBeingDismissed, !presenter.isBeingPresented,
    presenter.transitionCoordinator == nil
  else { return nil }
  return presenter
}
