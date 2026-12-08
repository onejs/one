package dev.peach.core;

import android.app.Activity;
import android.content.Context;
import android.util.SparseArray;
import android.view.MotionEvent;
import android.view.View;
import com.facebook.react.bridge.BridgeReactContext;
import com.facebook.react.bridge.WritableMap;
import com.facebook.react.touch.JSResponderHandler;
import com.facebook.react.uimanager.ReactStylesDiffMap;
import com.facebook.react.uimanager.ThemedReactContext;
import com.facebook.react.uimanager.events.BatchEventDispatchedListener;
import com.facebook.react.uimanager.events.Event;
import com.facebook.react.uimanager.events.EventDispatcher;
import com.facebook.react.uimanager.events.EventDispatcherListener;
import com.facebook.react.uimanager.events.EventDispatcherProvider;
import com.facebook.react.uimanager.events.RCTEventEmitter;
import dev.onejs.one.OneKotlinHostManager;
import dev.onejs.one.OneKotlinHostView;
import dev.onejs.onenative.OneNativeReservedRegionsProviderManager;
import dev.onejs.onenative.OneNativeReservedRegionsProviderView;
import java.util.HashMap;
import java.util.Map;
import java.util.function.BiConsumer;
import org.json.JSONObject;

final class PeachOneViewHost implements EventDispatcher {
  private static final class HostContext extends BridgeReactContext implements EventDispatcherProvider {
    private final EventDispatcher dispatcher;

    HostContext(Activity activity, EventDispatcher dispatcher) {
      super(activity.getApplicationContext());
      this.dispatcher = dispatcher;
      onHostResume(activity);
    }

    @Override public EventDispatcher getEventDispatcher() { return dispatcher; }
  }

  private final HostContext reactContext;
  private final OneKotlinHostManager kotlin = new OneKotlinHostManager();
  private final OneNativeReservedRegionsProviderManager regions =
      new OneNativeReservedRegionsProviderManager();
  private final JSResponderHandler responder = new JSResponderHandler();
  private final SparseArray<BiConsumer<String, String>> events = new SparseArray<>();
  private final Map<String, Object> eventTypes = new HashMap<>();

  PeachOneViewHost(PeachActivity activity) {
    reactContext = new HostContext(activity, this);
    eventTypes.putAll(kotlin.getExportedCustomDirectEventTypeConstants());
    eventTypes.putAll(regions.getExportedCustomDirectEventTypeConstants());
  }

  PeachMount.KotlinSourceView createKotlinSource(Context context, Runnable takeTouch, BiConsumer<String, String> listener) {
    return new KotlinSourceView(new ThemedReactContext(reactContext, context, null, -1), takeTouch, listener);
  }

  PeachMount.ReservedRegionsView createReservedRegions(Context context, BiConsumer<String, String> listener) {
    OneNativeReservedRegionsProviderView provider =
        regions.createView(View.generateViewId(), new ThemedReactContext(reactContext, context, null, -1),
            null, null, responder);
    events.put(provider.getId(), listener);
    return new PeachMount.ReservedRegionsView(provider, () -> {
      events.remove(provider.getId());
      regions.onDropViewInstance(provider);
    });
  }

  private final RCTEventEmitter emitter = this::receiveEvent;

  private final class KotlinSourceView extends PeachMount.KotlinSourceView {
    private final OneKotlinHostView content;
    private final Runnable takeTouch;

    KotlinSourceView(ThemedReactContext context, Runnable takeTouch, BiConsumer<String, String> listener) {
      super(context);
      this.takeTouch = takeTouch;
      content = kotlin.createView(View.generateViewId(), context, null, null, responder);
      events.put(content.getId(), listener);
      setClipChildren(false);
      addView(content, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
    }

    @Override void configure(PeachMount.KotlinSourceProps props) {
      Map<String, Object> updates = new HashMap<>();
      updates.put("source", props.source);
      updates.put("view", props.view);
      updates.put("contractHash", props.contractHash);
      updates.put("props", props.props);
      kotlin.updateProperties(content, new ReactStylesDiffMap(PeachReactProps.map(updates)));
    }

    @Override void dispose() {
      events.remove(content.getId());
      kotlin.onDropViewInstance(content);
    }

    @Override public boolean dispatchTouchEvent(MotionEvent event) {
      boolean handled = super.dispatchTouchEvent(event);
      if (handled) takeTouch.run();
      return handled;
    }
  }

  private void receiveEvent(int tag, String name, WritableMap data) {
    BiConsumer<String, String> send = events.get(tag);
    Object constants = eventTypes.get(name);
    if (send == null || !(constants instanceof Map)) return;
    Object registration = ((Map<?, ?>) constants).get("registrationName");
    if (registration instanceof String)
      send.accept((String) registration, data == null ? "{}" : new JSONObject(data.toHashMap()).toString());
  }

  @Override public void dispatchEvent(Event<?> event) {
    event.dispatch(emitter);
    event.dispose();
  }

  @Override public void dispatchAllEvents() {}
  @Override public void addListener(EventDispatcherListener listener) {}
  @Override public void removeListener(EventDispatcherListener listener) {}
  @Override public void addBatchEventDispatchedListener(BatchEventDispatchedListener listener) {}
  @Override public void removeBatchEventDispatchedListener(BatchEventDispatchedListener listener) {}
  @Override public void onCatalystInstanceDestroyed() {}
}
