package dev.peach.core;

import android.content.Context;
import android.graphics.Color;
import com.google.android.gms.maps.CameraUpdateFactory;
import com.google.android.gms.maps.GoogleMap;
import com.google.android.gms.maps.MapView;
import com.google.android.gms.maps.model.BitmapDescriptorFactory;
import com.google.android.gms.maps.model.CameraPosition;
import com.google.android.gms.maps.model.CircleOptions;
import com.google.android.gms.maps.model.LatLng;
import com.google.android.gms.maps.model.Marker;
import com.google.android.gms.maps.model.MarkerOptions;
import com.google.android.gms.maps.model.PolygonOptions;
import com.google.android.gms.maps.model.PolylineOptions;
import java.util.ArrayList;
import java.util.List;
import java.util.Objects;
import java.util.function.BiConsumer;
import java.util.function.BooleanSupplier;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

// UI.Map on the Google Maps SDK, compiled in only when the manifest carries
// native.app.android.googleMapsApiKey. the camera moves only when the app
// passes a new one; markers and overlays are replaced when they change.
final class PeachMap extends PeachMount.MapHost {
  private static final int STROKE = Color.BLACK;
  private final MapView view;
  private final BiConsumer<String, String> events;
  private final float density;
  private final List<Runnable> overlays = new ArrayList<>();
  private final List<Runnable> pins = new ArrayList<>();
  private GoogleMap map;
  private PeachMount.MapProps pending, applied;

  PeachMap(Context context, Runnable takeNativeTouch, BooleanSupplier canStartTouch,
           BiConsumer<String, String> events) {
    super(context, takeNativeTouch, canStartTouch);
    this.events = events;
    density = context.getResources().getDisplayMetrics().density;
    view = new MapView(context);
    view.onCreate(null);
    view.onStart();
    view.onResume();
    addView(view, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
    view.getMapAsync(ready -> {
      map = ready;
      map.setOnCameraIdleListener(() -> {
        CameraPosition camera = map.getCameraPosition();
        send("onNativeUiMapCameraMove", point(camera.target.latitude, camera.target.longitude)
            .put("zoom", camera.zoom));
      });
      map.setOnMarkerClickListener(marker -> {
        send("onNativeUiMapMarkerClick", new Payload().put("id", marker.getTag()));
        return false;
      });
      map.setOnMapClickListener(at -> send("onNativeUiMapClick", point(at.latitude, at.longitude)));
      if (pending != null) apply(pending);
    });
  }

  @Override void configure(PeachMount.MapProps props) {
    pending = props;
    if (map != null) apply(props);
  }

  @Override void close() {
    view.onPause();
    view.onStop();
    view.onDestroy();
  }

  private void apply(PeachMount.MapProps props) {
    try {
      if (applied == null || applied.latitude != props.latitude
          || applied.longitude != props.longitude || applied.zoom != props.zoom)
        map.moveCamera(CameraUpdateFactory.newLatLngZoom(
            new LatLng(props.latitude, props.longitude), (float) props.zoom));
      if (applied == null || !Objects.equals(applied.markers, props.markers)) {
        for (Runnable remove : pins) remove.run();
        pins.clear();
        JSONArray markers = new JSONArray(props.markers);
        for (int index = 0; index < markers.length(); index++) {
          JSONObject item = markers.getJSONObject(index);
          String tint = item.optString("tint");
          Marker marker = map.addMarker(new MarkerOptions()
              .position(new LatLng(item.getDouble("latitude"), item.getDouble("longitude")))
              .title(item.optString("title").isEmpty() ? null : item.getString("title"))
              .icon(BitmapDescriptorFactory.defaultMarker(
                  tint.isEmpty() ? BitmapDescriptorFactory.HUE_RED : hue(color(tint, Color.RED)))));
          if (marker == null) continue;
          marker.setTag(item.getString("id"));
          pins.add(marker::remove);
        }
      }
      if (applied == null || !Objects.equals(applied.overlays, props.overlays)) {
        for (Runnable remove : overlays) remove.run();
        overlays.clear();
        JSONObject model = new JSONObject(props.overlays);
        JSONArray lines = model.getJSONArray("polylines");
        for (int index = 0; index < lines.length(); index++) {
          JSONObject line = lines.getJSONObject(index);
          overlays.add(map.addPolyline(new PolylineOptions().addAll(points(line))
              .color(color(line.optString("color"), STROKE))
              .width(width(line.optDouble("width", 0))))::remove);
        }
        JSONArray polygons = model.getJSONArray("polygons");
        for (int index = 0; index < polygons.length(); index++) {
          JSONObject polygon = polygons.getJSONObject(index);
          overlays.add(map.addPolygon(new PolygonOptions().addAll(points(polygon))
              .fillColor(color(polygon.optString("color"), Color.TRANSPARENT))
              .strokeColor(color(polygon.optString("lineColor"), STROKE))
              .strokeWidth(width(polygon.optDouble("lineWidth", 0))))::remove);
        }
        JSONArray circles = model.getJSONArray("circles");
        for (int index = 0; index < circles.length(); index++) {
          JSONObject circle = circles.getJSONObject(index);
          JSONObject center = circle.getJSONObject("center");
          overlays.add(map.addCircle(new CircleOptions()
              .center(new LatLng(center.getDouble("latitude"), center.getDouble("longitude")))
              .radius(circle.getDouble("radius"))
              .fillColor(color(circle.optString("color"), Color.TRANSPARENT))
              .strokeColor(color(circle.optString("lineColor"), STROKE))
              .strokeWidth(width(circle.optDouble("lineWidth", 0))))::remove);
        }
      }
      applied = props;
    } catch (JSONException invalid) {
      throw new IllegalArgumentException("Invalid UI.Map properties", invalid);
    }
  }

  private static List<LatLng> points(JSONObject shape) throws JSONException {
    JSONArray coordinates = shape.getJSONArray("coordinates");
    List<LatLng> points = new ArrayList<>(coordinates.length());
    for (int index = 0; index < coordinates.length(); index++) {
      JSONObject point = coordinates.getJSONObject(index);
      points.add(new LatLng(point.getDouble("latitude"), point.getDouble("longitude")));
    }
    return points;
  }

  // a 2 point stroke when the app gives no width, as on iOS
  private float width(double points) {
    return (float) ((points > 0 ? points : 2) * density);
  }

  // #rrggbb or #rrggbbaa, which mapValidation already checked
  private static int color(String hex, int fallback) {
    if (hex.isEmpty()) return fallback;
    long value = Long.parseLong(hex.substring(1), 16);
    return hex.length() == 7 ? (int) (0xff000000L | value)
        : (int) (((value & 0xff) << 24) | (value >>> 8));
  }

  private static float hue(int color) {
    float[] hsv = new float[3];
    Color.colorToHSV(color, hsv);
    return hsv[0];
  }

  private static Payload point(double latitude, double longitude) {
    return new Payload().put("latitude", latitude).put("longitude", longitude);
  }

  private void send(String event, Payload payload) {
    events.accept(event, payload.json.toString());
  }

  // event payloads hold only finite numbers and strings
  private static final class Payload {
    final JSONObject json = new JSONObject();

    Payload put(String key, Object value) {
      try {
        json.put(key, value);
      } catch (JSONException nonfinite) {
        throw new IllegalStateException(nonfinite);
      }
      return this;
    }
  }
}
