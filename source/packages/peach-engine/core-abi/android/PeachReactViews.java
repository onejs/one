package dev.peach.core;

import android.util.SparseArray;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewTreeObserver;
import com.facebook.react.bridge.ReadableMap;
import com.facebook.react.bridge.UiThreadUtil;
import com.facebook.react.bridge.WritableArray;
import com.facebook.react.bridge.WritableMap;
import com.facebook.react.touch.JSResponderHandler;
import com.facebook.react.uimanager.IViewGroupManager;
import com.facebook.react.uimanager.ReactStylesDiffMap;
import com.facebook.react.uimanager.ThemedReactContext;
import com.facebook.react.uimanager.ViewManager;
import com.facebook.react.uimanager.events.BatchEventDispatchedListener;
import com.facebook.react.uimanager.events.Event;
import com.facebook.react.uimanager.events.EventDispatcher;
import com.facebook.react.uimanager.events.EventDispatcherListener;
import com.facebook.react.uimanager.events.RCTEventEmitter;
import com.facebook.react.uimanager.events.TouchEvent;
import dev.onejs.onenative.OneNativeBackdropGroup;
import java.util.HashMap;
import java.util.IdentityHashMap;
import java.util.Map;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.function.BiConsumer;
import java.util.function.Predicate;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachReactViews implements EventDispatcher, RCTEventEmitter {
  private final Map<String, ViewManager<?, ?>> managers = new HashMap<>();
  private final SparseArray<BiConsumer<String, String>> targets = new SparseArray<>();
  // react roots a view group opens in another window report touches by the group's tag
  private final SparseArray<Predicate<MotionEvent>> touchRoots = new SparseArray<>();
  private final CopyOnWriteArrayList<EventDispatcherListener> listeners = new CopyOnWriteArrayList<>();
  private final CopyOnWriteArrayList<BatchEventDispatchedListener> batches = new CopyOnWriteArrayList<>();
  private final JSResponderHandler responder = new JSResponderHandler();

  void register(ViewManager<?, ?> manager) { managers.put(manager.getName(), manager); }

  PeachMount.KotlinSourceView host(ThemedReactContext context, Runnable takeTouch,
      BiConsumer<String, String> events, Predicate<MotionEvent> coreTouch) {
    return new PeachMount.KotlinSourceView(context) {
      private Mounted<?> mounted;
      private JSONObject previous = new JSONObject();
      private OneNativeBackdropGroup overlay;
      private final Map<View, int[]> frames = new IdentityHashMap<>();
      private final int[] anchor = new int[2];
      private final ViewTreeObserver.OnPreDrawListener relayout = () -> {
        finishChildren();
        return true;
      };

      @SuppressWarnings("unchecked")
      private IViewGroupManager<View> group() {
        return mounted != null && mounted.manager instanceof IViewGroupManager
            ? (IViewGroupManager<View>) mounted.manager : null;
      }

      private int indexOf(IViewGroupManager<View> group, View child) {
        for (int index = group.getChildCount(mounted.view) - 1; index >= 0; index--)
          if (group.getChildAt(mounted.view, index) == child) return index;
        return -1;
      }

      @Override OneNativeBackdropGroup childContainer() {
        if (group() != null) return null;
        if (overlay == null) {
          overlay = new OneNativeBackdropGroup(getContext());
          addView(overlay, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        }
        return overlay;
      }

      @Override boolean placesChildren() { return group() != null; }

      @Override void placeChild(View child, int index) {
        IViewGroupManager<View> group = group();
        int at = indexOf(group, child);
        if (at == index) return;
        if (at >= 0) group.removeViewAt(mounted.view, at);
        group.addView(mounted.view, child, index);
        // a child the group shows in another window draws there, outside this view's frames
        child.getViewTreeObserver().removeOnPreDrawListener(relayout);
        child.getViewTreeObserver().addOnPreDrawListener(relayout);
      }

      // react native lays out a view group's children at their yoga frames unless the group does
      @Override void layoutChild(View child, int left, int top, int width, int height) {
        int[] frame = frames.get(child);
        boolean moved = frame == null || frame[0] != left || frame[1] != top || frame[2] != width || frame[3] != height;
        if (moved) frames.put(child, frame = new int[] {left, top, width, height});
        if ((moved || child.isLayoutRequested()) && !group().needsCustomLayoutForChildren())
          layoutAt(child, frame);
      }

      @Override void finishChildren() {
        IViewGroupManager<View> group = group();
        if (group == null || group.needsCustomLayoutForChildren()) return;
        for (Map.Entry<View, int[]> entry : frames.entrySet())
          if (entry.getKey().isLayoutRequested()) layoutAt(entry.getKey(), entry.getValue());
      }

      @Override void removeChild(View child) {
        frames.remove(child);
        child.getViewTreeObserver().removeOnPreDrawListener(relayout);
        IViewGroupManager<View> group = group();
        int at = group == null ? -1 : indexOf(group, child);
        if (at >= 0) group.removeViewAt(mounted.view, at);
      }

      @Override void configure(PeachMount.KotlinSourceProps props) {
        ViewManager<?, ?> manager = managers.get(props.view);
        if (manager == null) throw new IllegalArgumentException("No Android view manager for " + props.view);
        try {
          JSONObject next = new JSONObject(props.props);
          JSONObject delta = new JSONObject();
          for (java.util.Iterator<String> keys = previous.keys(); keys.hasNext();) {
            String key = keys.next();
            if (!next.has(key)) delta.put(key, JSONObject.NULL);
          }
          for (java.util.Iterator<String> keys = next.keys(); keys.hasNext();) {
            String key = keys.next();
            if (!next.get(key).equals(previous.opt(key))) delta.put(key, next.get(key));
          }
          previous = next;
          ReactStylesDiffMap update = new ReactStylesDiffMap((ReadableMap) PeachReactProps.value(delta));
          if (mounted == null) {
            int tag = Integer.parseInt(props.contractHash);
            targets.put(tag, events);
            mounted = new Mounted<>(manager, context, tag, update);
            addView(mounted.view, 0, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
            touchRoots.put(tag, event -> {
              // the group lays its root out like this view, so its local points are this view's
              getLocationInWindow(anchor);
              MotionEvent local = MotionEvent.obtain(event);
              local.offsetLocation(anchor[0], anchor[1]);
              try {
                return coreTouch.test(local);
              } finally {
                local.recycle();
              }
            });
          } else if (delta.length() != 0) mounted.update(update);
        } catch (JSONException e) {
          throw new IllegalArgumentException("Invalid properties for " + props.view, e);
        }
      }

      @Override void dispose() {
        if (mounted == null) return;
        targets.remove(mounted.view.getId());
        touchRoots.remove(mounted.view.getId());
        frames.clear();
        removeView(mounted.view);
        mounted.drop();
        mounted = null;
      }

      @Override public boolean dispatchTouchEvent(MotionEvent event) {
        boolean handled = super.dispatchTouchEvent(event);
        if (handled) takeTouch.run();
        return handled;
      }
    };
  }

  private static void layoutAt(View child, int[] frame) {
    child.measure(View.MeasureSpec.makeMeasureSpec(frame[2], View.MeasureSpec.EXACTLY),
        View.MeasureSpec.makeMeasureSpec(frame[3], View.MeasureSpec.EXACTLY));
    child.layout(frame[0], frame[1], frame[0] + frame[2], frame[1] + frame[3]);
  }

  private final class Mounted<T extends View> {
    final ViewManager<T, ?> manager;
    final T view;

    Mounted(ViewManager<T, ?> manager, ThemedReactContext context, int tag, ReactStylesDiffMap props) {
      this.manager = manager;
      view = manager.createView(tag, context, props, null, responder);
    }

    void update(ReactStylesDiffMap props) { manager.updateProperties(view, props); }
    void drop() { manager.onDropViewInstance(view); }
  }

  @Override public void receiveEvent(int tag, String name, WritableMap body) {
    String payload = body == null ? "{}" : new JSONObject(body.toHashMap()).toString();
    UiThreadUtil.runOnUiThread(() -> {
      BiConsumer<String, String> target = targets.get(tag);
      if (target != null) target.accept(name, payload);
    });
  }

  @Override public void receiveTouches(String name, WritableArray touches, WritableArray changed) {
    throw new UnsupportedOperationException("One dispatches touches through the native input host");
  }

  @Override public void dispatchEvent(Event<?> event) {
    for (EventDispatcherListener listener : listeners) listener.onEventDispatch(event);
    if (event instanceof TouchEvent) {
      Predicate<MotionEvent> root = touchRoots.get(event.getViewTag());
      if (root != null) root.test(((TouchEvent) event).getMotionEvent());
      event.dispose();
      return;
    }
    event.dispatch(this);
    event.dispose();
    dispatchAllEvents();
  }

  @Override public void dispatchAllEvents() {
    for (BatchEventDispatchedListener listener : batches) listener.onBatchEventDispatched();
  }

  @Override public void addListener(EventDispatcherListener listener) { listeners.add(listener); }
  @Override public void removeListener(EventDispatcherListener listener) { listeners.remove(listener); }
  @Override public void addBatchEventDispatchedListener(BatchEventDispatchedListener listener) { batches.add(listener); }
  @Override public void removeBatchEventDispatchedListener(BatchEventDispatchedListener listener) { batches.remove(listener); }
  @Override public void onCatalystInstanceDestroyed() {
    targets.clear();
    listeners.clear();
    batches.clear();
  }
}
