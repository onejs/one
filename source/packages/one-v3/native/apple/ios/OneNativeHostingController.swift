import SwiftUI
import UIKit

@MainActor
protocol OneNativeHostingAttachment: AnyObject {
  func detach()
}

struct OneNativeDeferredFocus: UITraitDefinition, UITraitBridgedEnvironmentKey {
  static let defaultValue = false

  static func read(from traits: UITraitCollection) -> Bool { traits[Self.self] }
  static func write(to traits: inout UIMutableTraits, value: Bool) { traits[Self.self] = value }
}

public class OneNativePresentationContentController: UIViewController {
  public override func viewDidLoad() {
    super.viewDidLoad()
    traitOverrides[OneNativeDeferredFocus.self] = true
  }

  public override func viewDidAppear(_ animated: Bool) {
    super.viewDidAppear(animated)
    guard parent == nil else { return }
    // let the presentation's completion start any dismissal requested during the animation first.
    DispatchQueue.main.async { [weak self] in
      guard let self, viewIfLoaded?.window != nil, !isBeingDismissed else { return }
      traitOverrides[OneNativeDeferredFocus.self] = false
    }
  }
}

private extension EnvironmentValues {
  var oneNativeDeferredFocus: Bool { self[OneNativeDeferredFocus.self] }
}

private struct OneNativeTextFocus: ViewModifier {
  @Environment(\.oneNativeDeferredFocus) private var deferred
  @FocusState private var focused: Bool
  let requested: Bool
  let onChange: (Bool) -> Void

  func body(content: Content) -> some View {
    content.focused($focused)
      .onChange(of: requested && !deferred, initial: true) { _, next in
        if focused != next { focused = next }
      }
      .onChange(of: focused) { _, next in onChange(next) }
  }
}

extension View {
  func oneNativeTextFocus(_ requested: Bool, onChange: @escaping (Bool) -> Void) -> some View {
    modifier(OneNativeTextFocus(requested: requested, onChange: onChange))
  }
}

extension UIView {
  func oneNativeSyncTextFocus(_ focused: Bool) {
    guard window != nil, focused != isFirstResponder else { return }
    if focused {
      if !traitCollection[OneNativeDeferredFocus.self] { becomeFirstResponder() }
    } else {
      resignFirstResponder()
    }
  }

  var oneNativeContainingController: UIViewController? {
    var responder = next
    while let current = responder {
      if let controller = current as? UIViewController { return controller }
      responder = current.next
    }
    return nil
  }

  func oneNativeDetachMovedHosts(to parent: UIViewController?) {
    for child in subviews {
      if let controller = child.next as? UIViewController, controller.viewIfLoaded === child {
        if let oldParent = controller.parent, oldParent !== parent {
          (controller as? OneNativeHostingAttachment)?.detach()
        }
      } else {
        child.oneNativeDetachMovedHosts(to: parent)
      }
    }
  }
}

extension UISwitch {
  private static var refreshedTrackBackdropKey: UInt8 = 0

  func oneNativeRefreshTrackBackdrop() {
    guard #available(iOS 27.0, *), window != nil,
      let backdrop = trackBackdrop(in: self),
      style == .sliding,
      objc_getAssociatedObject(backdrop, &UISwitch.refreshedTrackBackdropKey) == nil else { return }
    objc_setAssociatedObject(backdrop, &UISwitch.refreshedTrackBackdropKey, true, .OBJC_ASSOCIATION_RETAIN_NONATOMIC)

    // reapply the system material after swiftui has laid out the switch so the
    // backdrop picks up its continuous corner radius without clipping the thumb.
    DispatchQueue.main.async { [weak backdrop] in
      guard let backdrop, let color = backdrop.backgroundColor else { return }
      backdrop.backgroundColor = nil
      backdrop.backgroundColor = color
    }
  }

  private func trackBackdrop(in container: UIView) -> UIView? {
    for child in container.subviews {
      if child.bounds.size == bounds.size, child.layer.cornerRadius > 0,
        child.backgroundColor != nil, child.layer.backgroundColor == nil {
        return child
      }
      if let backdrop = trackBackdrop(in: child) { return backdrop }
    }
    return nil
  }
}

final class OneNativeHostingController<Content: View>: UIHostingController<Content>, OneNativeHostingAttachment {
  var isAttached: Bool { view.superview != nil }

  // a host that fills its screen is that screen's content, as a hosting controller pushed
  // on a navigation controller is. swiftui writes navigationTitle, toolbar, searchable and
  // the content scroll view onto this controller, which is a child the bar never reads, so
  // they are carried to the screen controller the host sits in. only a host created with
  // screenNavigation records the item, since recording starts before swiftui first writes it.
  var forwardsScreenNavigation = false {
    didSet { if forwardsScreenNavigation != oldValue { updateScreenNavigation() } }
  }
  private var navigationForwarder: OneNativeNavigationItemForwarder?
  var recordsScreenNavigation: Bool { navigationForwarder != nil }

  // react native placed the host's box, so by default the hosted view ignores the insets
  // it would inherit from the screen. uikit computes them from where the box sits when it
  // lays out, and a transform moving the box never lays it out again: a control that
  // mounts under the status bar (a toast entering from off screen) keeps its content
  // inset out of the box. screen chrome that sits against those edges (a navigation
  // stack's bar, a tab bar, a sheet) passes screenInsets to keep them.
  init(rootView: Content, screenInsets: Bool = false, screenNavigation: Bool = false) {
    super.init(rootView: rootView)
    if !screenInsets { safeAreaRegions = [] }
    if screenNavigation { navigationForwarder = OneNativeNavigationItemForwarder(source: navigationItem) }
  }

  @available(*, unavailable)
  required init?(coder: NSCoder) { fatalError("init(coder:) is not supported") }

  override func viewDidLayoutSubviews() {
    super.viewDidLayoutSubviews()
    if #available(iOS 27.0, *) { refreshSwitchTracks(in: view) }
  }

  private func refreshSwitchTracks(in container: UIView) {
    for child in container.subviews {
      // slotted UIKit content owns its switch layout.
      if child is OneNativeSlot.Container { continue }
      if let control = child as? UISwitch {
        control.oneNativeRefreshTrackBackdrop()
      } else if !(child.next is UIViewController) {
        refreshSwitchTracks(in: child)
      }
    }
  }

  // the parent is the view controller whose view is the nearest ancestor of the host,
  // the first view controller on the responder chain: uikit resolves that same
  // controller when the hosted view is added and raises
  // UIViewControllerHierarchyInconsistency for any other parent, so the parent is
  // never redirected. two controllers cannot take the child at all, because their
  // children are their content: a UITabBarController's children are its tabs, and
  // react-native-screens casts every one of them to a tab screen; a
  // UINavigationController's children are its stack, so addChild pushes the host
  // as a new screen with an empty bar and a back button. a host inside either
  // controller's own chrome (a bottom accessory, a navigation bar item) is hosted
  // without containment, as a plain subview.
  func attach(to host: UIView) {
    guard host.window != nil else { hostLeftWindow(host); return }
    let nearest = host.oneNativeContainingController
    let parent: UIViewController? =
      (nearest == nil || nearest is UITabBarController || nearest is UINavigationController)
      ? nil : nearest
    if view.superview !== host || self.parent !== parent {
      detach()
      parent?.addChild(self)
      view.backgroundColor = .clear
      view.frame = host.bounds
      view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
      host.addSubview(view)
      if parent != nil { didMove(toParent: parent) }
      updateScreenNavigation()
      followStyle(of: host)
    }
    view.frame = host.bounds
  }

  // a contained host takes its traits from the parent controller, not from the view it sits
  // in, so a scheme set on the content's views (a mounted color-scheme) would skip its native
  // controls. it follows its host view whenever the two differ, and inherits as usual otherwise.
  private weak var styledHost: UIView?
  private var hostStyleChanges: (any UITraitChangeRegistration)?

  private func followStyle(of host: UIView) {
    if styledHost !== host {
      stopFollowingStyle()
      styledHost = host
      hostStyleChanges = host.registerForTraitChanges([UITraitUserInterfaceStyle.self]) { [weak self] (host: UIView, _: UITraitCollection) in
        self?.matchStyle(of: host)
      }
    }
    matchStyle(of: host)
  }

  private func matchStyle(of host: UIView) {
    let style = host.traitCollection.userInterfaceStyle
    let next = parent == nil || parent?.traitCollection.userInterfaceStyle == style ? UIUserInterfaceStyle.unspecified : style
    if overrideUserInterfaceStyle != next { overrideUserInterfaceStyle = next }
  }

  private func stopFollowingStyle() {
    if let host = styledHost, let changes = hostStyleChanges { host.unregisterForTraitChanges(changes) }
    styledHost = nil
    hostStyleChanges = nil
    overrideUserInterfaceStyle = .unspecified
  }

  // a host that only presents (a sheet, cover, alert or file importer) draws nothing in
  // place, so it presents from the top of its window's presentation chain, the way the
  // web's top layer stacks a dialog over one already open: uikit refuses to present from a
  // controller whose context is already presenting. the hosted view sits empty in the
  // topmost presented controller, and keeps its place while its own presentation is up.
  func attachPresenter(to host: UIView, keepingPlace: Bool) {
    guard host.window != nil else { hostLeftWindow(host); return }
    if keepingPlace && isAttached && view.superview !== host { return }
    guard !keepingPlace, let top = Self.presentationTop(over: host) else {
      view.isUserInteractionEnabled = true
      attach(to: host)
      return
    }
    guard view.superview !== top.view || parent !== top else { return }
    detach()
    top.addChild(self)
    view.backgroundColor = .clear
    view.isUserInteractionEnabled = false
    view.autoresizingMask = []
    view.frame = .zero
    top.view.addSubview(view)
    didMove(toParent: top)
  }

  // the controller presented over the one the host sits in, past any on its way out, or nil
  // when nothing is. a presented container's children are its content, as in attach, so
  // the presenter is its visible child.
  private static func presentationTop(over host: UIView) -> UIViewController? {
    guard var base = host.oneNativeContainingController else { return nil }
    while let parent = base.parent { base = parent }
    var top = base
    while let presented = top.presentedViewController, !presented.isBeingDismissed { top = presented }
    guard top !== base else { return nil }
    while true {
      if let navigation = top as? UINavigationController, let visible = navigation.topViewController {
        top = visible
      } else if let tabs = top as? UITabBarController, let selected = tabs.selectedViewController {
        top = selected
      } else {
        return top
      }
    }
  }

  // a covered screen leaves the window but keeps its views, and uikit moves a screen out of
  // the window for a moment while it pushes or switches tabs. its hosts stay attached, since
  // attaching again rebuilds the whole swiftui tree; a host react native removed is no longer
  // inside its parent's view and detaches. parentless chrome stays hosted while its own
  // superview is out of the window too.
  func hostLeftWindow(_ host: UIView) {
    if viewIfLoaded?.superview === host {
      if let parent {
        if host.isDescendant(of: parent.view) { return }
      } else if let container = host.superview, container.window == nil {
        return
      }
    } else if let parent, viewIfLoaded?.superview === parent.view, parent.view.window != nil {
      // a presenter hosted in the topmost presentation stays with it
      return
    }
    detach()
  }

  override func willMove(toParent newParent: UIViewController?) {
    if newParent == nil, let parent {
      navigationForwarder?.target = nil
      for edge in [NSDirectionalRectEdge.top, .bottom] {
        if let scroll = contentScrollView(for: edge), parent.contentScrollView(for: edge) === scroll {
          parent.setContentScrollView(nil, for: edge)
        }
      }
      stopFollowingStyle()
    }
    super.willMove(toParent: newParent)
  }

  func detach() {
    guard isAttached || parent != nil else { return }
    if parent != nil { willMove(toParent: nil) } else { stopFollowingStyle() }
    view.removeFromSuperview()
    if parent != nil { removeFromParent() }
  }

  override func setContentScrollView(_ scrollView: UIScrollView?, for edge: NSDirectionalRectEdge) {
    super.setContentScrollView(scrollView, for: edge)
    if forwardsScreenNavigation { parent?.setContentScrollView(scrollView, for: edge) }
  }

  private func updateScreenNavigation() {
    guard forwardsScreenNavigation, let parent else { navigationForwarder?.target = nil; return }
    navigationForwarder?.target = parent.navigationItem
    for edge in [NSDirectionalRectEdge.top, .bottom] {
      if let scroll = contentScrollView(for: edge) { parent.setContentScrollView(scroll, for: edge) }
    }
  }
}

// mirrors the fields swiftui sets on a hosting controller's item onto its screen's item.
// the screen's owner (react-native-screens) rewrites its whole item whenever the screen's
// options change or it reappears, so a field the view declared is put back as soon as
// anything else writes it: the view's own modifiers own those fields, as they do for a
// pushed hosting controller. fields the view never set stay with the screen's options.
// it observes the item from before swiftui first renders, so it learns what the view set
// from the writes alone: reading a field uikit never set can run that field's lazy default.
final class OneNativeNavigationItemForwarder: NSObject {
  private static let keys: [String] = {
    var keys = [
      "title", "titleView", "prompt", "largeTitleDisplayMode", "style", "hidesBackButton",
      "backButtonTitle", "backButtonDisplayMode", "backBarButtonItem", "backAction",
      "leftItemsSupplementBackButton", "leftBarButtonItems", "rightBarButtonItems",
      "leadingItemGroups", "centerItemGroups", "trailingItemGroups", "pinnedTrailingGroup",
      "customizationIdentifier", "additionalOverflowItems", "titleMenuProvider", "renameDelegate",
      "documentProperties", "searchController", "hidesSearchBarWhenScrolling",
      "preferredSearchBarPlacement", "standardAppearance", "compactAppearance",
      "scrollEdgeAppearance", "compactScrollEdgeAppearance",
    ]
    if #available(iOS 26.0, *) {
      keys += [
        "attributedTitle", "subtitle", "attributedSubtitle", "subtitleView", "largeTitle",
        "largeSubtitle", "largeAttributedSubtitle", "largeSubtitleView",
        "searchBarPlacementAllowsToolbarIntegration", "searchBarPlacementAllowsExternalIntegration",
      ]
    }
    return keys
  }()

  private let source: UINavigationItem
  // the fields the view has written; a field it later resets to the default stays owned,
  // so the reset reaches the screen too.
  private var owned = Set<String>()
  private var applying = false

  var target: UINavigationItem? {
    didSet {
      guard target !== oldValue else { return }
      for key in owned {
        oldValue?.removeObserver(self, forKeyPath: key)
        target?.addObserver(self, forKeyPath: key, context: nil)
        apply(key)
      }
    }
  }

  init(source: UINavigationItem) {
    self.source = source
    super.init()
    for key in Self.keys { source.addObserver(self, forKeyPath: key, options: [.old, .new], context: nil) }
  }

  deinit {
    for key in Self.keys { source.removeObserver(self, forKeyPath: key) }
    for key in owned { target?.removeObserver(self, forKeyPath: key) }
  }

  private static func unwrapped(_ raw: Any?) -> AnyObject? {
    guard let raw, !(raw is NSNull) else { return nil }
    return raw as AnyObject
  }

  private static func same(_ a: AnyObject?, _ b: AnyObject?) -> Bool {
    switch (a, b) {
    case (nil, nil): return true
    case let (a?, b?): return a === b || a.isEqual(b)
    case let (a?, nil), let (nil, a?): return (a as? NSArray)?.count == 0
    }
  }

  private func claim(_ key: String) {
    guard owned.insert(key).inserted else { return }
    target?.addObserver(self, forKeyPath: key, context: nil)
  }

  private func apply(_ key: String) {
    guard !applying, let target else { return }
    let value = source.value(forKey: key) as AnyObject?
    guard !Self.same(target.value(forKey: key) as AnyObject?, value) else { return }
    applying = true
    target.setValue(value, forKey: key)
    applying = false
  }

  override func observeValue(
    forKeyPath keyPath: String?, of object: Any?, change: [NSKeyValueChangeKey: Any]?,
    context: UnsafeMutableRawPointer?
  ) {
    guard let keyPath else { return }
    if (object as AnyObject?) === source, !owned.contains(keyPath) {
      // swiftui writes unchanged defaults (hidesBackButton=false, backAction=nil) and
      // unconditionally sets leftItemsSupplementBackButton=true even without leading items.
      if keyPath == "leftItemsSupplementBackButton" { return }
      if Self.same(Self.unwrapped(change?[.oldKey]), Self.unwrapped(change?[.newKey])) { return }
      claim(keyPath)
      if (keyPath == "leftBarButtonItems" || keyPath == "leadingItemGroups")
        && source.leftItemsSupplementBackButton
      {
        claim("leftItemsSupplementBackButton")
        apply("leftItemsSupplementBackButton")
      }
    }
    if owned.contains(keyPath) { apply(keyPath) }
  }
}
