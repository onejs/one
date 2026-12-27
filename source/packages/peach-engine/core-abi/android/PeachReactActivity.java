package dev.peach.core;

import android.content.Context;
import android.content.Intent;
import android.content.res.AssetManager;
import android.graphics.Canvas;
import android.graphics.drawable.Drawable;
import android.widget.HorizontalScrollView;
import android.os.Bundle;
import android.util.SparseArray;
import android.view.MotionEvent;
import android.view.View;
import android.view.View.MeasureSpec;
import android.view.ViewGroup;
import com.facebook.react.bridge.BridgeReactContext;
import com.facebook.react.bridge.Callback;
import com.facebook.react.bridge.JavaScriptContextHolder;
import com.facebook.react.bridge.NativeModule;
import com.facebook.react.bridge.ReadableMap;
import com.facebook.react.bridge.RuntimeExecutor;
import com.facebook.react.bridge.LifecycleEventListener;
import com.facebook.react.bridge.UIManager;
import com.facebook.react.bridge.UiThreadUtil;
import com.facebook.react.common.LifecycleState;
import com.facebook.react.common.assets.ReactFontManager;
import com.facebook.react.internal.turbomodule.core.TurboModuleManager;
import com.facebook.react.module.annotations.ReactModule;
import com.facebook.react.modules.accessibilityinfo.AccessibilityInfoModule;
import com.facebook.react.modules.core.PermissionAwareActivity;
import com.facebook.react.modules.core.PermissionListener;
import com.facebook.react.soloader.OpenSourceMergedSoMapping;
import com.facebook.react.turbomodule.core.interfaces.CallInvokerHolder;
import com.facebook.react.uimanager.DisplayMetricsHolder;
import com.facebook.react.uimanager.RootView;
import com.facebook.react.uimanager.ThemedReactContext;
import com.facebook.react.uimanager.ViewManager;
import com.facebook.react.uimanager.events.EventDispatcher;
import com.facebook.react.uimanager.events.EventDispatcherProvider;
import com.facebook.react.views.scroll.ReactHorizontalScrollView;
import com.facebook.react.views.scroll.ReactScrollView;
import com.facebook.react.views.scroll.ReactScrollViewHelper;
import com.facebook.react.views.scroll.ScrollEventType;
import com.facebook.react.views.view.ReactDrawableHelper;
import com.facebook.soloader.SoLoader;
import com.margelo.nitro.NitroModules;
import dev.onejs.keyboard.OneKeyboardHost;
import java.io.IOException;
import java.util.Collection;
import java.util.Collections;
import java.util.WeakHashMap;
import org.json.JSONObject;

public class PeachReactActivity extends PeachActivity implements PermissionAwareActivity {
  private static final class NativeServiceContext extends BridgeReactContext
      implements EventDispatcherProvider {
    final PeachReactViews views = new PeachReactViews();
    Collection<NativeModule> viewModules = Collections.emptyList();
    JavaScriptContextHolder runtime;
    RuntimeExecutor executor;
    CallInvokerHolder invoker;
    TurboModuleManager modules;

    NativeServiceContext(Context application) {
      super(application);
    }

    @Override public JavaScriptContextHolder getJavaScriptContextHolder() { return runtime; }
    @Override public RuntimeExecutor getRuntimeExecutor() { return executor; }
    @Override public CallInvokerHolder getJSCallInvokerHolder() { return invoker; }
    @Override public boolean hasActiveReactInstance() { return runtime != null; }
    @Override public boolean hasReactInstance() { return runtime != null; }
    @Override public boolean isBridgeless() { return true; }

    // One mounts the views itself. Native modules may subscribe to Fabric only when present.
    @Override public UIManager getFabricUIManager() { return null; }

    @Override public Collection<NativeModule> getNativeModules() {
      if (modules == null) return viewModules;
      Collection<NativeModule> active = new java.util.ArrayList<>(modules.getModules());
      active.addAll(viewModules);
      return active;
    }

    @Override public NativeModule getNativeModule(String name) {
      for (NativeModule module : viewModules) if (name.equals(module.getName())) return module;
      return modules == null ? null : modules.getModule(name);
    }

    @Override public <T extends NativeModule> T getNativeModule(Class<T> type) {
      ReactModule module = type.getAnnotation(ReactModule.class);
      return module == null ? null : type.cast(getNativeModule(module.name()));
    }

    @Override public <T extends NativeModule> boolean hasNativeModule(Class<T> type) {
      ReactModule module = type.getAnnotation(ReactModule.class);
      return modules != null && module != null && modules.hasModule(module.name());
    }

    @Override public EventDispatcher getEventDispatcher() {
      return views;
    }

    @Override public void addLifecycleEventListener(LifecycleEventListener listener) {
      onUiThread(() -> {
        super.addLifecycleEventListener(listener);
        // react only replays resume when it owns the js runtime.
        if (runtime == null && getLifecycleState() == LifecycleState.RESUMED) listener.onHostResume();
      });
    }

    @Override public void removeLifecycleEventListener(LifecycleEventListener listener) {
      onUiThread(() -> super.removeLifecycleEventListener(listener));
    }

    private static void onUiThread(Runnable task) {
      if (UiThreadUtil.isOnUiThread()) task.run();
      else UiThreadUtil.runOnUiThread(task);
    }
  }

  private static NativeServiceContext reactContext;

  protected static void attachReactViews(Collection<NativeModule> modules,
      Collection<? extends ViewManager<?, ?>> managers) {
    reactContext.viewModules = modules;
    for (ViewManager<?, ?> manager : managers) reactContext.views.register(manager);
  }

  @Override protected PeachMount.KotlinSourceView createKotlinSourceView(Context context, long node,
      Runnable takeTouch, java.util.function.BiConsumer<String, String> events) {
    return reactContext.views.host(new ThemedReactContext(reactContext, context, null, 1), takeTouch, events,
        event -> dispatchCoreTouch(event, node, () -> false));
  }

  protected static void attachReactRuntime(long pointer, RuntimeExecutor executor,
      CallInvokerHolder invoker, TurboModuleManager modules) {
    reactContext.executor = executor;
    reactContext.invoker = invoker;
    reactContext.modules = modules;
    reactContext.runtime = new JavaScriptContextHolder(pointer);
  }
  private OneKeyboardHost keyboard;
  private BridgeReactContext accessibilityContext;
  private AccessibilityInfoModule accessibilityInfo;
  private final SparseArray<PermissionListener> permissionListeners = new SparseArray<>();

  @Override protected RootFrame createRootView() { return new ReactRootFrame(); }

  private final class ReactRootFrame extends RootFrame implements RootView {
    @Override public void onChildStartedNativeGesture(View child, MotionEvent event) {
      ScrollDrag drag = child instanceof ViewGroup ? scrollNodes.get(child) : null;
      if (drag != null) takeNativeScrollTouch(drag.node, child, event);
      else if (child == null) takeNativeTouch();
      else takeNativeTouch(child, event);
    }

    @Override public void onChildEndedNativeGesture(View child, MotionEvent event) {}

    @Override public void handleException(Throwable error) { throw new RuntimeException(error); }
  }

  private static final class ScrollDrag {
    final long node;
    int start;
    double travel;

    ScrollDrag(long node) { this.node = node; }
  }

  private final WeakHashMap<ViewGroup, ScrollDrag> scrollNodes = new WeakHashMap<>();
  private final ReactScrollViewHelper.ScrollListener scrollListener =
      new ReactScrollViewHelper.ScrollListener() {
        @Override public void onLayout(ViewGroup view) {}

        @Override public void onScroll(ViewGroup view, ScrollEventType type, float vx, float vy) {
          ScrollDrag drag = scrollNodes.get(view);
          if (drag == null) return;
          boolean horizontal = view instanceof HorizontalScrollView;
          int position = horizontal ? view.getScrollX() : view.getScrollY();
          int phase;
          switch (type) {
            case BEGIN_DRAG:
              drag.start = position;
              drag.travel = 0;
              phase = SCROLL_DRAG_BEGAN;
              break;
            case END_DRAG:
              float velocity = horizontal ? vx : vy;
              drag.travel = velocity != 0 ? -velocity : position - drag.start;
              phase = SCROLL_DRAG_ENDED;
              break;
            case MOMENTUM_BEGIN: phase = SCROLL_MOMENTUM_BEGAN; break;
            case MOMENTUM_END: phase = SCROLL_MOMENTUM_ENDED; break;
            case SCROLL: phase = SCROLL_MOVED; break;
            default: return;
          }
          float perSecond = phase == SCROLL_DRAG_ENDED ? 1000 : 0;
          publishNativeScroll(drag.node, phase, view.getScrollX(), view.getScrollY(),
              vx * perSecond, vy * perSecond);
          if (phase == SCROLL_MOMENTUM_ENDED) {
            double travel = drag.travel;
            drag.travel = 0;
            joinScrollEnd(drag.node, position, travel, 0);
          }
        }
      };

  private static void measureScrollContent(ViewGroup scroll, boolean horizontal) {
    View child = scroll.getChildAt(0);
    if (child == null) return;
    int width = MeasureSpec.makeMeasureSpec(scroll.getMeasuredWidth(),
        horizontal ? MeasureSpec.UNSPECIFIED : MeasureSpec.EXACTLY);
    int height = MeasureSpec.makeMeasureSpec(scroll.getMeasuredHeight(),
        horizontal ? MeasureSpec.EXACTLY : MeasureSpec.UNSPECIFIED);
    child.measure(width, height);
  }

  private static void layoutScrollContent(ViewGroup scroll) {
    View child = scroll.getChildAt(0);
    if (child != null) child.layout(0, 0, child.getMeasuredWidth(), child.getMeasuredHeight());
  }

  @Override protected ViewGroup createNativeScrollView(Context context, long node, boolean horizontal) {
    Context themed = context == this ? reactContext : new ThemedReactContext(reactContext, context, null, -1);
    class Horizontal extends ReactHorizontalScrollView implements PeachMount.NativeScrollView {
      private final PeachScrollSteps.Once once = new PeachScrollSteps.Once();
      private boolean drawing;

      Horizontal() { super(themed); setSendMomentumEvents(true); }

      @Override public boolean onInterceptTouchEvent(MotionEvent event) {
        if (event.getActionMasked() == MotionEvent.ACTION_DOWN) stopScrollSeek(node);
        return (event.getActionMasked() != MotionEvent.ACTION_MOVE
            || allowsNativeScrollPan(node, this, true)) && super.onInterceptTouchEvent(event);
      }

      @Override public boolean onTouchEvent(MotionEvent event) {
        return (event.getActionMasked() != MotionEvent.ACTION_MOVE
            || allowsNativeScrollPan(node, this, true)) && super.onTouchEvent(event);
      }

      @Override public void computeScroll() {
        if (once.now()) super.computeScroll();
        if (getFlingAnimator().isRunning()) glideGoesOn(this);
      }

      // a stretched edge asks to be drawn again for as long as it is held, and goes nowhere
      @Override public void draw(Canvas canvas) {
        drawing = true;
        PeachBackground cut = PeachBackground.beginDraw(this, canvas);
        try {
          super.draw(cut == null ? canvas : cut.content);
        } finally {
          if (cut != null) cut.endDraw(this, canvas);
          drawing = false;
        }
      }

      // its draw puts one's frame behind the animator's, which glides to a page
      @Override public void startFlingAnimator(int start, int end) {
        super.startFlingAnimator(start, end);
        invalidate();
      }

      @Override public void postInvalidateOnAnimation() {
        super.postInvalidateOnAnimation();
        if (!drawing) scrollGoesOn(this);
      }

      @Override public void flash() { flashScrollIndicators(); }

      @Override public void stopScrollAnimation() {
        abortAnimation();
        getFlingAnimator().cancel();
      }

      @Override public void scrollTo(int x, int y) {
        super.scrollTo(heldScrollX(this, x), heldScrollY(this, y));
      }

      @Override protected boolean overScrollBy(int deltaX, int deltaY, int scrollX, int scrollY,
          int scrollRangeX, int scrollRangeY, int maxOverScrollX, int maxOverScrollY, boolean isTouchEvent) {
        if (isScrollHeldX(this)) {
          deltaX = 0;
          scrollX = heldScrollX(this, scrollX);
        }
        if (isScrollHeldY(this)) {
          deltaY = 0;
          scrollY = heldScrollY(this, scrollY);
        }
        return super.overScrollBy(deltaX, deltaY, scrollX, scrollY,
            scrollRangeX, scrollRangeY, maxOverScrollX, maxOverScrollY, isTouchEvent);
      }

      @Override public void fling(int velocity) {
        if (isScrollHeldAxis(this, true)) return;
        if (velocity > 0) {
          int rest = ReactScrollViewHelper.predictFinalScrollPosition(this, velocity, 0, scrollEnd(node), 0).x;
          if (joinScrollEnd(node, rest, velocity, velocity)) return;
        }
        super.fling(velocity);
      }

      @Override protected void onMeasure(int width, int height) {
        super.onMeasure(width, height);
        measureScrollContent(this, true);
      }

      @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
        layoutScrollContent(this);
        super.onLayout(changed, l, t, r, b);
      }
    }
    class Vertical extends ReactScrollView implements PeachMount.NativeScrollView {
      private final PeachScrollSteps.Once once = new PeachScrollSteps.Once();
      private boolean drawing;

      Vertical() { super(themed); setSendMomentumEvents(true); }

      @Override public boolean onInterceptTouchEvent(MotionEvent event) {
        if (event.getActionMasked() == MotionEvent.ACTION_DOWN) stopScrollSeek(node);
        return (event.getActionMasked() != MotionEvent.ACTION_MOVE
            || allowsNativeScrollPan(node, this, false)) && super.onInterceptTouchEvent(event);
      }

      @Override public boolean onTouchEvent(MotionEvent event) {
        return (event.getActionMasked() != MotionEvent.ACTION_MOVE
            || allowsNativeScrollPan(node, this, false)) && super.onTouchEvent(event);
      }

      @Override public void computeScroll() {
        if (once.now()) super.computeScroll();
        if (getFlingAnimator().isRunning()) glideGoesOn(this);
      }

      // a stretched edge asks to be drawn again for as long as it is held, and goes nowhere
      @Override public void draw(Canvas canvas) {
        drawing = true;
        PeachBackground cut = PeachBackground.beginDraw(this, canvas);
        try {
          super.draw(cut == null ? canvas : cut.content);
        } finally {
          if (cut != null) cut.endDraw(this, canvas);
          drawing = false;
        }
      }

      // its draw puts one's frame behind the animator's, which glides to a page
      @Override public void startFlingAnimator(int start, int end) {
        super.startFlingAnimator(start, end);
        invalidate();
      }

      @Override public void postInvalidateOnAnimation() {
        super.postInvalidateOnAnimation();
        if (!drawing) scrollGoesOn(this);
      }

      @Override public void flash() { flashScrollIndicators(); }

      @Override public void stopScrollAnimation() {
        abortAnimation();
        getFlingAnimator().cancel();
      }

      @Override public void scrollTo(int x, int y) {
        super.scrollTo(heldScrollX(this, x), heldScrollY(this, y));
      }

      @Override protected boolean overScrollBy(int deltaX, int deltaY, int scrollX, int scrollY,
          int scrollRangeX, int scrollRangeY, int maxOverScrollX, int maxOverScrollY, boolean isTouchEvent) {
        if (isScrollHeldX(this)) {
          deltaX = 0;
          scrollX = heldScrollX(this, scrollX);
        }
        if (isScrollHeldY(this)) {
          deltaY = 0;
          scrollY = heldScrollY(this, scrollY);
        }
        return super.overScrollBy(deltaX, deltaY, scrollX, scrollY,
            scrollRangeX, scrollRangeY, maxOverScrollX, maxOverScrollY, isTouchEvent);
      }

      @Override public void fling(int velocity) {
        if (isScrollHeldAxis(this, false)) return;
        if (velocity > 0) {
          int rest = ReactScrollViewHelper.predictFinalScrollPosition(this, 0, velocity, 0, scrollEnd(node)).y;
          if (joinScrollEnd(node, rest, velocity, velocity)) return;
        }
        super.fling(velocity);
      }

      @Override protected void onMeasure(int width, int height) {
        super.onMeasure(width, height);
        measureScrollContent(this, false);
      }

      @Override protected void onLayout(boolean changed, int l, int t, int r, int b) {
        layoutScrollContent(this);
        super.onLayout(changed, l, t, r, b);
      }
    }
    ViewGroup view = horizontal ? new Horizontal() : new Vertical();
    scrollNodes.put(view, new ScrollDrag(node));
    return view;
  }

  @Override protected void onCreate(Bundle state) {
    DisplayMetricsHolder.initDisplayMetricsIfNotInitialized(this);
    if (reactContext == null) {
      try {
        SoLoader.init(this, OpenSourceMergedSoMapping.INSTANCE);
      } catch (IOException error) {
        throw new IllegalStateException("Could not initialize Android native libraries", error);
      }
      reactContext = new NativeServiceContext(getApplicationContext());
      NitroModules.setApplicationContext(reactContext);
      loadNativePackages();
    }
    accessibilityContext = new BridgeReactContext(getApplicationContext()) {
      @Override public boolean hasActiveReactInstance() { return hasAttachedRuntime(); }

      @Override public void emitDeviceEvent(String name, Object value) {
        emitAccessibilityState(name, (Boolean) value);
      }
    };
    accessibilityInfo = new AccessibilityInfoModule(accessibilityContext);
    accessibilityInfo.initialize();
    ReactScrollViewHelper.addScrollListener(scrollListener);
    super.onCreate(state);
    keyboard = new OneKeyboardHost(findViewById(android.R.id.content));
  }

  @Override protected void onKeyboardTransition(int phase, float height, long duration, int target) {
    keyboard.transition(phase, height, duration, target);
  }

  protected void loadNativePackages() {
    System.loadLibrary("bun");
    System.loadLibrary("peach");
    System.loadLibrary("peachnitro");
    System.loadLibrary("OneAndroidKeyboard");
  }

  @Override protected double androidAccessibilityInfo(
      String operation, double argument, String announcement) {
    double[] result = {0};
    Callback receive = values -> {
      Object value = values[0];
      result[0] = value instanceof Boolean ? ((Boolean) value ? 1 : 0) : ((Number) value).doubleValue();
    };
    switch (operation) {
      case "available": return 1;
      case "isAccessibilityServiceEnabled": accessibilityInfo.isAccessibilityServiceEnabled(receive); break;
      case "isGrayscaleEnabled": accessibilityInfo.isGrayscaleEnabled(receive); break;
      case "isHighTextContrastEnabled": accessibilityInfo.isHighTextContrastEnabled(receive); break;
      case "isInvertColorsEnabled": accessibilityInfo.isInvertColorsEnabled(receive); break;
      case "isReduceMotionEnabled": accessibilityInfo.isReduceMotionEnabled(receive); break;
      case "isTouchExplorationEnabled": accessibilityInfo.isTouchExplorationEnabled(receive); break;
      case "getRecommendedTimeoutMillis": accessibilityInfo.getRecommendedTimeoutMillis(argument, receive); break;
      case "setAccessibilityFocus": accessibilityInfo.setAccessibilityFocus(argument); break;
      case "announceForAccessibility": accessibilityInfo.announceForAccessibility(announcement); break;
      default: throw new IllegalArgumentException("Unknown AccessibilityInfo operation " + operation);
    }
    return result[0];
  }

  @Override protected PeachText.TypefaceResolver typefaceResolver() {
    AssetManager assets = getAssets();
    ReactFontManager fonts = ReactFontManager.getInstance();
    return (family, weight, italic) -> family == null
        ? PeachText.systemTypeface(null, weight, italic)
        : fonts.getTypeface(family, weight, italic, assets);
  }

  @Override protected Drawable createViewDrawable(JSONObject props) {
    return props == null ? null : ReactDrawableHelper.createDrawableFromJSDescription(
        this, (ReadableMap) PeachReactProps.value(props));
  }

  @Override protected void onResume() {
    super.onResume();
    reactContext.onHostResume(this);
    accessibilityContext.onHostResume(this);
  }

  @Override protected void onPause() {
    accessibilityContext.onHostPause();
    reactContext.onHostPause();
    super.onPause();
  }

  @Override protected void onDestroy() {
    keyboard.close();
    accessibilityContext.onHostDestroy();
    accessibilityInfo.invalidate();
    ReactScrollViewHelper.removeScrollListener(scrollListener);
    scrollNodes.clear();
    if (reactContext.getCurrentActivity() == this) reactContext.onHostDestroy();
    super.onDestroy();
  }

  @Override protected void onNewIntent(Intent intent) {
    super.onNewIntent(intent);
    reactContext.onNewIntent(this, intent);
  }

  @Override protected void onActivityResult(int code, int result, Intent data) {
    super.onActivityResult(code, result, data);
    reactContext.onActivityResult(this, code, result, data);
  }

  @Override public void requestPermissions(String[] permissions, int code, PermissionListener listener) {
    permissionListeners.put(code, listener);
    requestPermissions(permissions, code);
  }

  @Override public void onRequestPermissionsResult(int code, String[] permissions, int[] results) {
    super.onRequestPermissionsResult(code, permissions, results);
    PermissionListener listener = permissionListeners.get(code);
    if (listener != null && listener.onRequestPermissionsResult(code, permissions, results)
        && permissionListeners.get(code) == listener)
      permissionListeners.remove(code);
  }
}
