import SwiftUI
import UIKit

final class OneNativeSlotLayoutHost {
  weak var view: UIView?
}

private struct OneNativeSlotLayoutHostKey: EnvironmentKey {
  static let defaultValue: OneNativeSlotLayoutHost? = nil
}

final class OneNativeSlotScrollState {
  private weak var parent: OneNativeSlotScrollState?
  private var localScrolling = false
  private var lastNotified = false
  private var listeners: [(id: ObjectIdentifier, callback: (Bool) -> Void)] = []

  var isScrolling: Bool {
    localScrolling || (parent?.isScrolling ?? false)
  }

  func setParent(_ next: OneNativeSlotScrollState?) {
    guard parent !== next else { return }
    parent?.removeListener(ObjectIdentifier(self))
    parent = next
    parent?.addListener(ObjectIdentifier(self)) { [weak self] _ in
      self?.propagateChange()
    }
    propagateChange()
  }

  func setLocalScrolling(_ scrolling: Bool) {
    guard localScrolling != scrolling else { return }
    localScrolling = scrolling
    propagateChange()
  }

  private func propagateChange() {
    let now = isScrolling
    guard now != lastNotified else { return }
    lastNotified = now
    for entry in listeners {
      entry.callback(now)
    }
  }

  func addListener(_ id: ObjectIdentifier, _ callback: @escaping (Bool) -> Void) {
    if let index = listeners.firstIndex(where: { $0.id == id }) {
      listeners[index].callback = callback
    } else {
      listeners.append((id, callback))
    }
  }

  func removeListener(_ id: ObjectIdentifier) {
    listeners.removeAll { $0.id == id }
  }

  deinit {
    parent?.removeListener(ObjectIdentifier(self))
  }
}

private struct OneNativeSlotScrollStateKey: EnvironmentKey {
  static let defaultValue: OneNativeSlotScrollState? = nil
}

extension EnvironmentValues {
  var oneNativeSlotLayoutHost: OneNativeSlotLayoutHost? {
    get { self[OneNativeSlotLayoutHostKey.self] }
    set { self[OneNativeSlotLayoutHostKey.self] = newValue }
  }

  var oneNativeSlotScrollState: OneNativeSlotScrollState? {
    get { self[OneNativeSlotScrollStateKey.self] }
    set { self[OneNativeSlotScrollStateKey.self] = newValue }
  }
}

@available(iOS 18, *)
private struct OneNativeSlotScrollTracking: ViewModifier {
  @Environment(\.oneNativeSlotScrollState) private var ancestorScrollState
  @State private var scrollState = OneNativeSlotScrollState()

  func body(content: Content) -> some View {
    let _ = scrollState.setParent(ancestorScrollState)
    content
      .environment(\.oneNativeSlotScrollState, scrollState)
      .onScrollPhaseChange { _, phase in
        scrollState.setLocalScrolling(phase != .idle)
      }
  }
}

extension View {
  @ViewBuilder func oneNativeSlotScrollTracking() -> some View {
    if #available(iOS 18, *) {
      modifier(OneNativeSlotScrollTracking())
    } else {
      self
    }
  }
}

// any hosting controller, whatever its root view
@MainActor private protocol OneNativeSafeAreaRegionsHost: AnyObject {
  var safeAreaRegions: SafeAreaRegions { get set }
}
extension UIHostingController: OneNativeSafeAreaRegionsHost {}

struct OneNativeSlot: UIViewRepresentable {
  @Environment(\.oneNativeSlotScrollState) private var scrollState
  enum Mode { case fill, passive, presented }
  let content: UIView
  let mode: Mode
  weak var layoutHost: UIView?
  var onLayout: ((CGRect) -> Void)?
  var onWindowChange: ((ObjectIdentifier, Bool) -> Void)?
  // the measured React Native content size, when the host reports one. a
  // presented host sizing to its content reads it as the ideal size; zero
  // keeps the proposal, as every other host does.
  var measuredWidth: CGFloat = 0
  var measuredHeight: CGFloat = 0
  // navigation columns and stacks host React Native scroll views inside a
  // representable SwiftUI cannot inspect, so they name the visible scroll view
  // on their hosting controller for scroll-edge effects and bar tracking.
  var registersContentScrollView = false

  func makeUIView(context: Context) -> Container { Container(content: content) }
  func updateUIView(_ view: Container, context: Context) {
    var needsLayout = false
    if view.content !== content {
      // a recycled react view can already sit in another slot, so only release
      // the previous content while this slot still holds it. a live slot still
      // referencing it takes it over, so the release cannot strand its row blank.
      if view.content.superview === view {
        let previous = view.content
        previous.removeFromSuperview()
        Container.rehomeContent(previous, excluding: view)
      }
      view.content = content
      needsLayout = true
    }
    if view.mode != mode || view.layoutHost !== layoutHost {
      view.mode = mode
      view.layoutHost = layoutHost
      view.invalidateReportedFrame()
      needsLayout = true
    }
    view.onLayout = onLayout
    view.onWindowChange = onWindowChange
    if view.bindScrollState(scrollState) { needsLayout = true }
    view.registersContentScrollView = registersContentScrollView
    view.isUserInteractionEnabled = mode != .passive
    view.accessibilityElementsHidden = mode == .passive
    let wasAttached = view.content.superview === view
    view.claimContent()
    if !wasAttached && view.content.superview === view { needsLayout = true }
    view.syncContentScrollView()
    if needsLayout || view.content.frame != view.bounds { view.setNeedsLayout() }
  }
  func sizeThatFits(_ proposal: ProposedViewSize, uiView: Container, context: Context) -> CGSize? {
    CGSize(
      width: measuredWidth > 0 ? measuredWidth : (proposal.width ?? UIView.noIntrinsicMetric),
      height: measuredHeight > 0 ? measuredHeight : (proposal.height ?? UIView.noIntrinsicMetric)
    )
  }
  static func dismantleUIView(_ view: Container, coordinator: ()) {
    view.onLayout = nil
    view.bindScrollState(nil)
    view.clearContentScrollView()
    // swiftui can update this slot after its replacement mounted, handing the
    // content back here; hand it to a live slot on the way out instead of
    // orphaning the replacement's row.
    if view.content.superview === view {
      view.content.removeFromSuperview()
      Container.rehomeContent(view.content, excluding: view)
    }
  }

  final class Container: UIView {
    // containers still referencing each content view, so a release can hand
    // content to a live container instead of orphaning it. entries hold weak
    // references and compact on access.
    private final class WeakContainer {
      weak var container: Container?
      init(_ container: Container) { self.container = container }
    }
    private static var containersByContent = [ObjectIdentifier: [WeakContainer]]()

    private static func track(_ container: Container, content: UIView) {
      let key = ObjectIdentifier(content)
      var boxes = (containersByContent[key] ?? []).filter { $0.container != nil }
      if !boxes.contains(where: { $0.container === container }) {
        boxes.append(WeakContainer(container))
      }
      containersByContent[key] = boxes
    }

    private static func untrack(_ container: Container, content: UIView) {
      let key = ObjectIdentifier(content)
      guard let boxes = containersByContent[key] else { return }
      let kept = boxes.filter { $0.container != nil && $0.container !== container }
      if kept.isEmpty { containersByContent.removeValue(forKey: key) }
      else { containersByContent[key] = kept }
    }

    // mount parentless content in another live on-window container referencing
    // it, so a teardown releasing content cannot strand the replacement blank.
    // only swiftui-side releases rehome: fabric recycles unmounted views in the
    // same transaction and asserts they have no superview, so composition
    // teardown leaves content parentless.
    static func rehomeContent(_ content: UIView, excluding: Container, onlyIfDetached: Bool = true) {
      if onlyIfDetached, content.superview != nil { return }
      let key = ObjectIdentifier(content)
      guard let boxes = containersByContent[key] else { return }
      let kept = boxes.filter { $0.container != nil }
      if kept.isEmpty { containersByContent.removeValue(forKey: key) }
      else { containersByContent[key] = kept }
      for box in kept {
        guard let other = box.container, other !== excluding else { continue }
        guard other.content === content, other.window != nil else { continue }
        other.claimContent()
        other.setNeedsLayout()
        return
      }
    }

    var content: UIView {
      didSet {
        reportedFrame = nil
        if oldValue !== content {
          Self.untrack(self, content: oldValue)
          Self.track(self, content: content)
        }
      }
    }
    var mode = Mode.passive
    weak var layoutHost: UIView?
    var onLayout: ((CGRect) -> Void)?
    var onWindowChange: ((ObjectIdentifier, Bool) -> Void)?
    var scrolling = false
    private weak var scrollState: OneNativeSlotScrollState?
    var registersContentScrollView = false
    private weak var registeredScrollView: UIScrollView?
    private weak var registeredController: UIViewController?
    private var reportedFrame: CGRect?
    private var hasWindow = false
    func invalidateReportedFrame() { reportedFrame = nil }
    @discardableResult
    func bindScrollState(_ next: OneNativeSlotScrollState?) -> Bool {
      if scrollState !== next {
        scrollState?.removeListener(ObjectIdentifier(self))
        scrollState = next
        next?.addListener(ObjectIdentifier(self)) { [weak self] isScrolling in
          guard let self, self.scrolling != isScrolling else { return }
          self.scrolling = isScrolling
          if !isScrolling { self.setNeedsLayout() }
        }
      }
      let nextScrolling = next?.isScrolling ?? false
      guard scrolling != nextScrolling else { return false }
      scrolling = nextScrolling
      return !nextScrolling
    }
    init(content: UIView) {
      self.content = content
      super.init(frame: .zero)
      Self.track(self, content: content)
    }
    deinit {
      scrollState?.removeListener(ObjectIdentifier(self))
      Self.untrack(self, content: content)
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) is unavailable") }

    // swiftUI can update a slot it is about to tear down after its replacement
    // has mounted, as when fabric recycles a host whose old graph is still alive.
    // hosts hand content to slots and never mount it themselves, so a slot takes
    // content only from nobody, another slot or its own host: content under any other
    // parent is a recycled react view fabric has since mounted elsewhere, often
    // in a subtree still off screen. wait for the slot's own controller before
    // moving content into it, since UIKit checks child containment on insertion.
    func claimContent() {
      guard window != nil, content.superview !== self else { return }
      if let holder = content.superview, !(holder is Container), holder !== layoutHost { return }
      let parent = oneNativeContainingController
      if content.superview?.oneNativeContainingController !== parent {
        content.oneNativeDetachMovedHosts(to: parent)
      }
      addSubview(content)
    }

    // react native content avoids the keyboard itself, as in a Modal. swiftui could keep
    // the inset of a keyboard that left while the presentation appeared, sizing this
    // slot to zero until a trait change, so the presentation never tracks it.
    private func dropPresentationKeyboardRegion() {
      var responder: UIResponder? = next
      while let current = responder, !(current is UIViewController) { responder = current.next }
      guard let host = responder as? OneNativeSafeAreaRegionsHost, host.safeAreaRegions != .container else { return }
      DispatchQueue.main.async { [weak host] in
        guard let host, host.safeAreaRegions != .container else { return }
        host.safeAreaRegions = .container
      }
    }

    func clearContentScrollView() {
      guard let previous = registeredScrollView else {
        registeredController = nil
        return
      }
      var next = registeredController ?? oneNativeContainingController
      while let current = next,
        !(current is UINavigationController),
        !(current is UISplitViewController),
        !(current is UITabBarController)
      {
        for edge in [NSDirectionalRectEdge.top, .bottom] {
          if current.contentScrollView(for: edge) === previous {
            current.setContentScrollView(nil, for: edge)
          }
        }
        next = current.parent
      }
      registeredScrollView = nil
      registeredController = nil
    }

    func syncContentScrollView() {
      guard registersContentScrollView, window != nil else { return }
      guard let owner = oneNativeContainingController else { return }
      if let previousOwner = registeredController, previousOwner !== owner {
        clearContentScrollView()
      }
      let scrollView = visibleContentScrollView(in: content)
      let previous = registeredScrollView
      var next: UIViewController? = owner
      while let current = next,
        !(current is UINavigationController),
        !(current is UISplitViewController),
        !(current is UITabBarController)
      {
        for edge in [NSDirectionalRectEdge.top, .bottom] {
          let existing = current.contentScrollView(for: edge)
          if let scrollView {
            if existing !== scrollView { current.setContentScrollView(scrollView, for: edge) }
          } else if let previous, existing === previous {
            current.setContentScrollView(nil, for: edge)
          }
        }
        next = current.parent
      }
      registeredScrollView = scrollView
      registeredController = scrollView != nil ? owner : nil
    }

    private func visibleContentScrollView(in view: UIView) -> UIScrollView? {
      var fallback: UIScrollView?
      func search(_ node: UIView) -> UIScrollView? {
        if node.isHidden || node.alpha <= 0.01 { return nil }
        for child in node.subviews {
          if child.isHidden || child.alpha <= 0.01 { continue }
          if let scrollView = child as? UIScrollView, !(scrollView is UITextView) {
            if scrollView is UITableView || scrollView is UICollectionView ||
              scrollView.alwaysBounceVertical || scrollView.contentSize.height > scrollView.bounds.height
            {
              return scrollView
            }
            if fallback == nil { fallback = scrollView }
          }
          if let found = search(child) { return found }
        }
        return nil
      }
      return search(view) ?? fallback
    }

    override func didMoveToWindow() {
      super.didMoveToWindow()
      let attached = window != nil
      if attached != hasWindow {
        hasWindow = attached
        onWindowChange?(ObjectIdentifier(self), attached)
      }
      guard window != nil else {
        clearContentScrollView()
        if content.superview === self {
          let movedContent = content
          // defer rehoming out of didMoveToWindow so view/controller reparenting never
          // mutates SwiftUI's AttributeGraph mid-pass.
          DispatchQueue.main.async { [weak self, weak movedContent] in
            guard let self, let movedContent, self.window == nil, movedContent.superview === self else { return }
            Container.rehomeContent(movedContent, excluding: self, onlyIfDetached: false)
          }
        }
        return
      }
      claimContent()
      syncContentScrollView()
      // a layout pass that ran before the slot had a window skipped sizing.
      setNeedsLayout()
    }

    override func layoutSubviews() {
      super.layoutSubviews()
      if window != nil, content.superview !== self,
        content.superview == nil || (content.superview is Container && content.superview?.window == nil)
      {
        claimContent()
      }
      if mode == .presented, window != nil { dropPresentationKeyboardRegion() }
      if registersContentScrollView, window != nil { syncContentScrollView() }
      guard mode != .passive, window != nil, bounds.width > 0, bounds.height > 0 else { return }
      content.frame = bounds
      // scrolling moves existing rows without changing their bounds. publish their
      // new origins once idle, but still size newly materialized lazy rows.
      if scrolling, reportedFrame?.size == bounds.size { return }
      if mode == .presented {
        let frame = CGRect(origin: .zero, size: bounds.size)
        if reportedFrame != frame {
          reportedFrame = frame
          onLayout?(frame)
        }
      } else if let layoutHost, let hostWindow = layoutHost.window, let myWindow = window {
        let frame: CGRect
        if myWindow === hostWindow {
          frame = convert(bounds, to: layoutHost)
        } else {
          let inMyWindow = convert(bounds, to: myWindow)
          let inHostWindow = myWindow.convert(inMyWindow, to: hostWindow)
          frame = layoutHost.convert(inHostWindow, from: hostWindow)
        }
        if reportedFrame != frame {
          reportedFrame = frame
          onLayout?(frame)
        }
      }
    }
  }
}

@objc public extension UIView {
  func oneNativeSyncContentScrollView() {
    var ancestor: UIView? = self
    while let view = ancestor {
      if let slot = view as? OneNativeSlot.Container, slot.registersContentScrollView {
        slot.syncContentScrollView()
        return
      }
      ancestor = view.superview
    }
  }
}
