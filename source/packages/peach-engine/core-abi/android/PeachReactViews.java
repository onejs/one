package dev.peach.core;

import android.util.SparseArray;
import android.view.MotionEvent;
import android.view.View;
import com.facebook.react.bridge.ReadableMap;
import com.facebook.react.bridge.UiThreadUtil;
import com.facebook.react.bridge.WritableArray;
import com.facebook.react.bridge.WritableMap;
import com.facebook.react.touch.JSResponderHandler;
import com.facebook.react.uimanager.ReactStylesDiffMap;
import com.facebook.react.uimanager.ThemedReactContext;
import com.facebook.react.uimanager.ViewManager;
import com.facebook.react.uimanager.events.BatchEventDispatchedListener;
import com.facebook.react.uimanager.events.Event;
import com.facebook.react.uimanager.events.EventDispatcher;
import com.facebook.react.uimanager.events.EventDispatcherListener;
import com.facebook.react.uimanager.events.RCTEventEmitter;
import java.util.HashMap;
import java.util.Map;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.function.BiConsumer;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachReactViews implements EventDispatcher, RCTEventEmitter {
  private final Map<String, ViewManager<?, ?>> managers = new HashMap<>();
  private final SparseArray<BiConsumer<String, String>> targets = new SparseArray<>();
  private final CopyOnWriteArrayList<EventDispatcherListener> listeners = new CopyOnWriteArrayList<>();
  private final CopyOnWriteArrayList<BatchEventDispatchedListener> batches = new CopyOnWriteArrayList<>();
  private final JSResponderHandler responder = new JSResponderHandler();

  void register(ViewManager<?, ?> manager) { managers.put(manager.getName(), manager); }

  PeachMount.KotlinSourceView host(ThemedReactContext context, Runnable takeTouch,
      BiConsumer<String, String> events) {
    return new PeachMount.KotlinSourceView(context) {
      private Mounted<?> mounted;
      private JSONObject previous = new JSONObject();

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
            addView(mounted.view, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
          } else if (delta.length() != 0) mounted.update(update);
        } catch (JSONException e) {
          throw new IllegalArgumentException("Invalid properties for " + props.view, e);
        }
      }

      @Override void dispose() {
        if (mounted == null) return;
        targets.remove(mounted.view.getId());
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
