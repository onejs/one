package dev.peach.core;

import android.Manifest;
import android.app.Activity;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.location.Address;
import android.location.Geocoder;
import android.location.Location;
import android.location.LocationListener;
import android.location.LocationManager;
import android.location.LocationRequest;
import android.net.Uri;
import android.os.Bundle;
import android.os.CancellationSignal;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;
import java.util.function.BiConsumer;
import java.util.function.Consumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

// One.Location on the platform LocationManager: the fused provider for
// positions, Geocoder for places (and MapServices.search), proximity alerts
// for region monitoring, and MapServices.directions on the app's Maps key.
// a status is notDetermined while Android would still show the prompt.
final class PeachLocation {
  private static final int FOREGROUND_PERMISSION = 0x6104;
  private static final int BACKGROUND_PERMISSION = 0x6105;
  private static final String REQUESTED = "one.location.requested";
  private static final String BACKGROUND_REQUESTED = "one.location.backgroundRequested";
  private static final String REGION = "dev.peach.core.LOCATION_REGION";
  private static final String REGION_SCHEME = "one-region";
  private static final int MAX_REGIONS = 20;
  private static final long RECENT_MS = 30_000;

  private final Activity activity;
  private final LocationManager manager;
  private final BiConsumer<String, String> emit;
  private final SharedPreferences preferences;
  private final List<BiConsumer<String, String>> permissionReplies = new ArrayList<>();
  private boolean requestingAlways;
  private final Map<Integer, Watch> watches = new HashMap<>();
  // read from the JS thread by monitoredRegions
  private final Map<String, Region> regions = new TreeMap<>();
  private BroadcastReceiver regionReceiver;
  private Location latest;

  PeachLocation(Activity activity, BiConsumer<String, String> emit) {
    this.activity = activity;
    this.manager = activity.getSystemService(LocationManager.class);
    this.emit = emit;
    this.preferences = activity.getPreferences(Activity.MODE_PRIVATE);
  }

  String sync(String method, String rawOptions) {
    try {
      JSONObject reply = new JSONObject();
      switch (method) {
        case "getPermissionStatus":
          return reply.put("value", status()).toString();
        case "mapsAvailable":
          return reply.put("value", mapsKey() != null).toString();
        case "monitoredRegions": {
          JSONArray list = new JSONArray();
          synchronized (regions) {
            for (Region region : regions.values()) list.put(region.json());
          }
          return reply.put("value", list).toString();
        }
        default:
          return new JSONObject().put("error", "E_NATIVE_SOURCE: Unknown Location method " + method).toString();
      }
    } catch (JSONException failure) {
      return "{\"error\":\"E_LOCATION_UNAVAILABLE: Location: invalid native reply\"}";
    }
  }

  void call(String method, JSONObject options, boolean resumed, BiConsumer<String, String> reply)
      throws JSONException {
    switch (method) {
      case "requestWhenInUsePermission":
        requestPermission(false, resumed, reply);
        return;
      case "requestAlwaysAuthorization":
        requestPermission(true, resumed, reply);
        return;
      case "getCurrentPosition":
        if (!foregroundGranted()) {
          reply.accept(null, "E_LOCATION_PERMISSION: Location.getCurrentPosition: location permission is required");
        } else if (!manager.isLocationEnabled()) {
          reply.accept(null, "E_LOCATION_UNAVAILABLE: Location.getCurrentPosition: location services are off");
        } else if (!watches.isEmpty() && recent(latest)) {
          reply.accept(position(latest).toString(), null);
        } else {
          currentLocation(location -> {
            if (location == null) {
              reply.accept(null, "E_LOCATION_UNAVAILABLE: Location.getCurrentPosition: no location fix");
              return;
            }
            try {
              reply.accept(position(location).toString(), null);
            } catch (JSONException failure) {
              reply.accept(null, "E_LOCATION_UNAVAILABLE: Location.getCurrentPosition: " + failure.getMessage());
            }
          });
        }
        return;
      case "watchPosition":
        watch(options.getInt("id"), options.getBoolean("background"), resumed, reply);
        return;
      case "clearWatch": {
        Watch watch = watches.remove(options.getInt("id"));
        if (watch != null) {
          manager.removeUpdates(watch);
          syncForegroundService();
        }
        break;
      }
      case "geocodeAddress": {
        String address = options.getString("address");
        if (address.trim().isEmpty()) {
          reply.accept(null, "E_LOCATION_GEOCODE: Location.geocodeAddress: address is required");
          return;
        }
        geocode(reply, "E_LOCATION_GEOCODE: Location.geocode: ", PeachLocation::place,
            geocoder -> geocoder.getFromLocationName(address, 5));
        return;
      }
      case "reverseGeocode": {
        double latitude = options.getDouble("latitude");
        double longitude = options.getDouble("longitude");
        if (!validCoordinate(latitude, longitude)) {
          reply.accept(null, "E_LOCATION_GEOCODE: Location.reverseGeocode: invalid coordinate");
          return;
        }
        geocode(reply, "E_LOCATION_GEOCODE: Location.geocode: ", PeachLocation::place,
            geocoder -> geocoder.getFromLocation(latitude, longitude, 5));
        return;
      }
      // MapServices.search: the platform has no place search, so a geocode bounded to the region
      case "searchPlaces": {
        String query = options.getString("query");
        JSONObject center = options.getJSONObject("center");
        double latitude = center.getDouble("latitude");
        double longitude = center.getDouble("longitude");
        double radius = options.getDouble("radiusMeters");
        if (query.trim().isEmpty() || !validCoordinate(latitude, longitude)
            || !(radius >= 100 && radius <= 50_000)) {
          reply.accept(null, "E_MAP_INPUT: MapServices.search: invalid query, center, or radius");
          return;
        }
        double latitudeDelta = radius / 111_320.0;
        double longitudeDelta = radius / (111_320.0 * Math.max(Math.cos(Math.toRadians(latitude)), 0.01));
        geocode(reply, "E_MAP_SEARCH: MapServices.search: ", PeachLocation::mapPlace,
            geocoder -> geocoder.getFromLocationName(query, 10,
                Math.max(-90, latitude - latitudeDelta), Math.max(-180, longitude - longitudeDelta),
                Math.min(90, latitude + latitudeDelta), Math.min(180, longitude + longitudeDelta)));
        return;
      }
      case "directions":
        directions(options, reply);
        return;
      case "startMonitoring":
        startMonitoring(options.getJSONObject("region"), reply);
        return;
      case "stopMonitoring": {
        Region region;
        synchronized (regions) {
          region = regions.remove(options.getString("identifier"));
        }
        if (region != null) manager.removeProximityAlert(region.intent);
        break;
      }
      case "requestState":
        requestState(options.getString("identifier"), reply);
        return;
      default:
        reply.accept(null, "E_NATIVE_SOURCE: Unknown Location method " + method);
        return;
    }
    reply.accept("null", null);
  }

  boolean onPermission(int code) {
    if (code == FOREGROUND_PERMISSION) {
      preferences.edit().putBoolean(REQUESTED, true).apply();
      if (requestingAlways && foregroundGranted() && canAskBackground()) {
        activity.requestPermissions(new String[] {Manifest.permission.ACCESS_BACKGROUND_LOCATION},
            BACKGROUND_PERMISSION);
        return true;
      }
    } else if (code == BACKGROUND_PERMISSION) {
      preferences.edit().putBoolean(BACKGROUND_REQUESTED, true).apply();
    } else {
      return false;
    }
    List<BiConsumer<String, String>> pending = new ArrayList<>(permissionReplies);
    permissionReplies.clear();
    requestingAlways = false;
    for (BiConsumer<String, String> reply : pending) reply.accept(JSONObject.quote(status()), null);
    return true;
  }

  void close() {
    for (Watch watch : watches.values()) manager.removeUpdates(watch);
    watches.clear();
    syncForegroundService();
    synchronized (regions) {
      for (Region region : regions.values()) manager.removeProximityAlert(region.intent);
      regions.clear();
    }
    if (regionReceiver != null) {
      activity.unregisterReceiver(regionReceiver);
      regionReceiver = null;
    }
  }

  private void requestPermission(boolean always, boolean resumed, BiConsumer<String, String> reply) {
    String verb = always ? "Location.requestAlwaysAuthorization" : "Location.requestWhenInUsePermission";
    if (!declared(Manifest.permission.ACCESS_FINE_LOCATION)) {
      reply.accept(null, "E_LOCATION_MANIFEST: " + verb + ": set native.app.location.whenInUse");
      return;
    }
    if (always && !declared(Manifest.permission.ACCESS_BACKGROUND_LOCATION)) {
      reply.accept(null, "E_LOCATION_MANIFEST: " + verb + ": set native.app.location.alwaysAndWhenInUse");
      return;
    }
    String[] permissions;
    int code;
    if (!foregroundGranted()) {
      if (!"notDetermined".equals(status())) {
        reply.accept(JSONObject.quote(status()), null);
        return;
      }
      permissions = new String[] {Manifest.permission.ACCESS_FINE_LOCATION,
          Manifest.permission.ACCESS_COARSE_LOCATION};
      code = FOREGROUND_PERMISSION;
    } else if (always && !granted(Manifest.permission.ACCESS_BACKGROUND_LOCATION) && canAskBackground()) {
      permissions = new String[] {Manifest.permission.ACCESS_BACKGROUND_LOCATION};
      code = BACKGROUND_PERMISSION;
    } else {
      reply.accept(JSONObject.quote(status()), null);
      return;
    }
    if (!permissionReplies.isEmpty()) {
      permissionReplies.add(reply);
      requestingAlways |= always;
      return;
    }
    if (!resumed) {
      reply.accept(null, "E_LOCATION_BACKGROUND: " + verb + ": app must be active");
      return;
    }
    permissionReplies.add(reply);
    requestingAlways = always;
    activity.requestPermissions(permissions, code);
  }

  private void watch(int id, boolean background, boolean resumed, BiConsumer<String, String> reply) {
    if (!foregroundGranted()) {
      reply.accept(null, "E_LOCATION_PERMISSION: Location.watchPosition: location permission is required");
      return;
    }
    if (background) {
      if (!declared(Manifest.permission.FOREGROUND_SERVICE_LOCATION)) {
        reply.accept(null, "E_LOCATION_MANIFEST: Location.watchPosition: set native.app.location.background");
        return;
      }
      if (!resumed) {
        reply.accept(null, "E_LOCATION_BACKGROUND: Location.watchPosition: start the background watch while active");
        return;
      }
    }
    if (watches.containsKey(id)) {
      reply.accept(null, "E_LOCATION_UNAVAILABLE: Location.watchPosition: duplicate watch");
      return;
    }
    Watch watch = new Watch(id, background);
    watches.put(id, watch);
    manager.requestLocationUpdates(provider(),
        new LocationRequest.Builder(1000).setQuality(LocationRequest.QUALITY_HIGH_ACCURACY).build(),
        activity.getMainExecutor(), watch);
    syncForegroundService();
    reply.accept("null", null);
    if (recent(latest)) watch.onLocationChanged(latest);
  }

  private void syncForegroundService() {
    boolean background = false;
    for (Watch watch : watches.values()) background |= watch.background;
    if (background) PeachForegroundService.start(activity, PeachForegroundService.LOCATION, null);
    else PeachForegroundService.stop(activity, PeachForegroundService.LOCATION);
  }

  private void startMonitoring(JSONObject input, BiConsumer<String, String> reply) throws JSONException {
    if (!foregroundGranted()) {
      reply.accept(null, "E_LOCATION_PERMISSION: Location.startMonitoring: location permission is required");
      return;
    }
    // proximity alerts need the precise grant
    if (!granted(Manifest.permission.ACCESS_FINE_LOCATION)) {
      reply.accept(null, "E_LOCATION_PERMISSION: Location.startMonitoring: precise location permission is required");
      return;
    }
    String identifier = input.getString("identifier").trim();
    if (identifier.isEmpty()) {
      reply.accept(null, "E_LOCATION_REGION: Location.startMonitoring: region identifier is required");
      return;
    }
    JSONObject center = input.getJSONObject("center");
    double latitude = center.getDouble("latitude");
    double longitude = center.getDouble("longitude");
    double radius = input.getDouble("radius");
    if (!validCoordinate(latitude, longitude)) {
      reply.accept(null, "E_LOCATION_REGION: Location.startMonitoring: region has an invalid coordinate");
      return;
    }
    if (!(radius > 0)) {
      reply.accept(null, "E_LOCATION_REGION: Location.startMonitoring: region radius must be greater than 0");
      return;
    }
    boolean entry = input.optBoolean("notifyOnEntry", true);
    boolean exit = input.optBoolean("notifyOnExit", true);
    Region previous;
    synchronized (regions) {
      previous = regions.get(identifier);
      if (previous == null && regions.size() >= MAX_REGIONS) {
        reply.accept(null, "E_LOCATION_GEOFENCING: Location.startMonitoring: at most 20 regions can be monitored");
        return;
      }
    }
    if (previous != null && previous.latitude == latitude && previous.longitude == longitude
        && previous.radius == radius && previous.notifyOnEntry == entry && previous.notifyOnExit == exit) {
      reply.accept("null", null);
      return;
    }
    if (previous != null) manager.removeProximityAlert(previous.intent);
    if (regionReceiver == null) {
      regionReceiver = new BroadcastReceiver() {
        @Override public void onReceive(Context context, Intent intent) {
          Uri data = intent.getData();
          if (data == null) return;
          crossed(data.getSchemeSpecificPart(),
              intent.getBooleanExtra(LocationManager.KEY_PROXIMITY_ENTERING, false));
        }
      };
      IntentFilter filter = new IntentFilter(REGION);
      filter.addDataScheme(REGION_SCHEME);
      activity.registerReceiver(regionReceiver, filter, Context.RECEIVER_NOT_EXPORTED);
    }
    // the system fills in the entering extra, so the intent is mutable; the package keeps it explicit
    PendingIntent intent = PendingIntent.getBroadcast(activity, 0,
        new Intent(REGION, Uri.fromParts(REGION_SCHEME, identifier, null)).setPackage(activity.getPackageName()),
        PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_MUTABLE);
    Region region = new Region(identifier, latitude, longitude, radius, entry, exit, intent);
    synchronized (regions) {
      regions.put(identifier, region);
    }
    manager.addProximityAlert(latitude, longitude, (float) radius, -1, intent);
    reply.accept("null", null);
  }

  private void crossed(String identifier, boolean entering) {
    Region region;
    synchronized (regions) {
      region = regions.get(identifier);
      if (region == null) return;
      region.state = entering ? "inside" : "outside";
    }
    if (entering ? !region.notifyOnEntry : !region.notifyOnExit) return;
    try {
      emit.accept("@one/Location/region", new JSONObject()
          .put("type", entering ? "enter" : "exit").put("region", region.json()).toString());
    } catch (JSONException ignored) {
    }
  }

  private void requestState(String identifier, BiConsumer<String, String> reply) {
    Region region;
    synchronized (regions) {
      region = regions.get(identifier);
    }
    if (region == null) {
      reply.accept(null, "E_LOCATION_REGION: Location.requestState: no monitored region with that identifier");
      return;
    }
    currentLocation(location -> {
      String state = "unknown";
      if (location != null) {
        float[] distance = new float[1];
        Location.distanceBetween(location.getLatitude(), location.getLongitude(),
            region.latitude, region.longitude, distance);
        state = distance[0] <= region.radius ? "inside" : "outside";
      }
      synchronized (regions) {
        region.state = state;
      }
      reply.accept(JSONObject.quote(state), null);
    });
  }

  private interface GeocodeQuery {
    List<Address> run(Geocoder geocoder) throws IOException;
  }

  private interface PlaceShape {
    JSONObject from(Address address) throws JSONException;
  }

  // Geocoder's synchronous queries run on every supported release; they block, so off the main thread
  @SuppressWarnings("deprecation")
  private void geocode(BiConsumer<String, String> reply, String failed, PlaceShape shape, GeocodeQuery query) {
    if (!Geocoder.isPresent()) {
      reply.accept(null, failed + "geocoding is unavailable on this device");
      return;
    }
    Geocoder geocoder = new Geocoder(activity);
    new Thread(() -> {
      try {
        List<Address> found = query.run(geocoder);
        JSONArray places = new JSONArray();
        if (found != null) {
          for (Address address : found) {
            if (address.hasLatitude() && address.hasLongitude()) places.put(shape.from(address));
          }
        }
        reply.accept(places.toString(), null);
      } catch (IOException | JSONException | IllegalArgumentException failure) {
        reply.accept(null, failed + failure.getMessage());
      }
    }, "one.location.geocode").start();
  }

  private static JSONObject place(Address address) throws JSONException {
    JSONObject place = new JSONObject()
        .put("latitude", address.getLatitude())
        .put("longitude", address.getLongitude());
    putOptional(place, "name", address.getFeatureName());
    putOptional(place, "street", address.getThoroughfare());
    putOptional(place, "houseNumber", address.getSubThoroughfare());
    putOptional(place, "city", address.getLocality());
    putOptional(place, "region", address.getAdminArea());
    putOptional(place, "postalCode", address.getPostalCode());
    putOptional(place, "country", address.getCountryName());
    putOptional(place, "isoCountryCode", address.getCountryCode());
    return place;
  }

  private static JSONObject mapPlace(Address address) throws JSONException {
    StringBuilder lines = new StringBuilder();
    for (int index = 0; index <= address.getMaxAddressLineIndex(); index++) {
      if (index > 0) lines.append(", ");
      lines.append(address.getAddressLine(index));
    }
    String name = address.getFeatureName();
    return new JSONObject()
        .put("name", name == null ? "" : name)
        .put("address", lines.toString())
        .put("coordinate", new JSONObject()
            .put("latitude", address.getLatitude()).put("longitude", address.getLongitude()));
  }

  private String mapsKey() {
    try {
      Bundle data = activity.getPackageManager()
          .getApplicationInfo(activity.getPackageName(), PackageManager.GET_META_DATA).metaData;
      return data == null ? null : data.getString("com.google.android.geo.API_KEY");
    } catch (PackageManager.NameNotFoundException failure) {
      return null;
    }
  }

  // MapServices.directions: Google's Routes API on the app's own key, sent with the
  // package and signing certificate an Android-restricted key checks
  private void directions(JSONObject options, BiConsumer<String, String> reply) throws JSONException {
    String key = mapsKey();
    if (key == null) {
      reply.accept(null, "E_MAP_UNAVAILABLE: MapServices.directions: set native.app.android.googleMapsApiKey");
      return;
    }
    JSONObject origin = options.getJSONObject("origin");
    JSONObject destination = options.getJSONObject("destination");
    if (!validCoordinate(origin.getDouble("latitude"), origin.getDouble("longitude"))
        || !validCoordinate(destination.getDouble("latitude"), destination.getDouble("longitude"))) {
      reply.accept(null, "E_MAP_INPUT: MapServices.directions: invalid coordinates");
      return;
    }
    String body = new JSONObject()
        .put("origin", waypoint(origin))
        .put("destination", waypoint(destination))
        .put("travelMode", "walking".equals(options.optString("transport")) ? "WALK" : "DRIVE")
        .toString();
    String certificate = signingCertificate();
    new Thread(() -> {
      try {
        HttpURLConnection connection = (HttpURLConnection)
            new URL("https://routes.googleapis.com/directions/v2:computeRoutes").openConnection();
        connection.setRequestMethod("POST");
        connection.setDoOutput(true);
        connection.setRequestProperty("Content-Type", "application/json");
        connection.setRequestProperty("X-Goog-Api-Key", key);
        connection.setRequestProperty("X-Goog-FieldMask", "routes.distanceMeters,routes.duration,"
            + "routes.polyline.encodedPolyline,routes.legs.steps.distanceMeters,"
            + "routes.legs.steps.navigationInstruction.instructions");
        connection.setRequestProperty("X-Android-Package", activity.getPackageName());
        if (certificate != null) connection.setRequestProperty("X-Android-Cert", certificate);
        try (OutputStream stream = connection.getOutputStream()) {
          stream.write(body.getBytes(StandardCharsets.UTF_8));
        }
        int status = connection.getResponseCode();
        InputStream input = status < 400 ? connection.getInputStream() : connection.getErrorStream();
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        if (input != null) {
          byte[] chunk = new byte[8192];
          for (int count; (count = input.read(chunk)) != -1; ) bytes.write(chunk, 0, count);
        }
        String text = new String(bytes.toByteArray(), StandardCharsets.UTF_8);
        if (status >= 400) {
          JSONObject error = new JSONObject(text.isEmpty() ? "{}" : text).optJSONObject("error");
          reply.accept(null, "E_MAP_DIRECTIONS: MapServices.directions: "
              + (error == null ? "HTTP " + status : error.optString("message", "HTTP " + status)));
          return;
        }
        JSONArray routes = new JSONObject(text).optJSONArray("routes");
        if (routes == null || routes.length() == 0) {
          reply.accept(null, "E_MAP_DIRECTIONS: MapServices.directions: no route found");
          return;
        }
        reply.accept(route(routes.getJSONObject(0)).toString(), null);
      } catch (IOException | JSONException | RuntimeException failure) {
        reply.accept(null, "E_MAP_DIRECTIONS: MapServices.directions: " + failure.getMessage());
      }
    }, "one.map.directions").start();
  }

  private static JSONObject waypoint(JSONObject point) throws JSONException {
    return new JSONObject().put("location", new JSONObject().put("latLng", new JSONObject()
        .put("latitude", point.getDouble("latitude")).put("longitude", point.getDouble("longitude"))));
  }

  private static JSONObject route(JSONObject route) throws JSONException {
    JSONArray steps = new JSONArray();
    JSONArray legs = route.optJSONArray("legs");
    for (int leg = 0; legs != null && leg < legs.length(); leg++) {
      JSONArray legSteps = legs.getJSONObject(leg).optJSONArray("steps");
      for (int index = 0; legSteps != null && index < legSteps.length(); index++) {
        JSONObject step = legSteps.getJSONObject(index);
        JSONObject instruction = step.optJSONObject("navigationInstruction");
        steps.put(new JSONObject()
            .put("instructions", instruction == null ? "" : instruction.optString("instructions"))
            .put("distanceMeters", step.optDouble("distanceMeters", 0)));
      }
    }
    String duration = route.optString("duration", "0s");
    JSONObject polyline = route.optJSONObject("polyline");
    return new JSONObject()
        .put("distanceMeters", route.optDouble("distanceMeters", 0))
        .put("expectedTravelTimeSeconds", Double.parseDouble(duration.substring(0, duration.length() - 1)))
        .put("polyline", decodePolyline(polyline == null ? "" : polyline.optString("encodedPolyline")))
        .put("steps", steps);
  }

  // Google's encoded polyline format: zigzag varints of 1e-5 degree deltas
  private static JSONArray decodePolyline(String encoded) throws JSONException {
    JSONArray points = new JSONArray();
    int index = 0, latitude = 0, longitude = 0;
    while (index < encoded.length()) {
      int[] delta = new int[2];
      for (int axis = 0; axis < 2; axis++) {
        int result = 0, shift = 0, value;
        do {
          value = encoded.charAt(index++) - 63;
          result |= (value & 0x1f) << shift;
          shift += 5;
        } while (value >= 0x20);
        delta[axis] = (result & 1) != 0 ? ~(result >> 1) : result >> 1;
      }
      latitude += delta[0];
      longitude += delta[1];
      points.put(new JSONObject().put("latitude", latitude / 1e5).put("longitude", longitude / 1e5));
    }
    return points;
  }

  private String signingCertificate() {
    try {
      Signature[] signers = activity.getPackageManager()
          .getPackageInfo(activity.getPackageName(), PackageManager.GET_SIGNING_CERTIFICATES)
          .signingInfo.getApkContentsSigners();
      byte[] digest = MessageDigest.getInstance("SHA-1").digest(signers[0].toByteArray());
      StringBuilder hex = new StringBuilder();
      for (byte value : digest) hex.append(String.format("%02X", value));
      return hex.toString();
    } catch (PackageManager.NameNotFoundException | NoSuchAlgorithmException failure) {
      return null;
    }
  }

  private static void putOptional(JSONObject object, String key, String value) throws JSONException {
    if (value != null) object.put(key, value);
  }

  private void currentLocation(Consumer<Location> done) {
    // full accuracy, as Core Location's default; the balanced default reads only the network provider
    manager.getCurrentLocation(provider(),
        new LocationRequest.Builder(0).setQuality(LocationRequest.QUALITY_HIGH_ACCURACY)
            .setDurationMillis(30_000).build(),
        new CancellationSignal(), activity.getMainExecutor(), location -> {
      if (location != null) latest = location;
      done.accept(location);
    });
  }

  private String provider() {
    if (manager.hasProvider(LocationManager.FUSED_PROVIDER)) return LocationManager.FUSED_PROVIDER;
    return granted(Manifest.permission.ACCESS_FINE_LOCATION)
        ? LocationManager.GPS_PROVIDER : LocationManager.NETWORK_PROVIDER;
  }

  private String status() {
    if (!foregroundGranted()) {
      return !preferences.getBoolean(REQUESTED, false)
          || activity.shouldShowRequestPermissionRationale(Manifest.permission.ACCESS_FINE_LOCATION)
          ? "notDetermined" : "denied";
    }
    return granted(Manifest.permission.ACCESS_BACKGROUND_LOCATION) ? "always" : "whenInUse";
  }

  private boolean canAskBackground() {
    return declared(Manifest.permission.ACCESS_BACKGROUND_LOCATION)
        && (!preferences.getBoolean(BACKGROUND_REQUESTED, false)
            || activity.shouldShowRequestPermissionRationale(Manifest.permission.ACCESS_BACKGROUND_LOCATION));
  }

  private boolean foregroundGranted() {
    return granted(Manifest.permission.ACCESS_FINE_LOCATION)
        || granted(Manifest.permission.ACCESS_COARSE_LOCATION);
  }

  private boolean granted(String permission) {
    return activity.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED;
  }

  private boolean declared(String permission) {
    try {
      String[] requested = activity.getPackageManager()
          .getPackageInfo(activity.getPackageName(), PackageManager.GET_PERMISSIONS).requestedPermissions;
      return requested != null && Arrays.asList(requested).contains(permission);
    } catch (PackageManager.NameNotFoundException failure) {
      return false;
    }
  }

  private static boolean validCoordinate(double latitude, double longitude) {
    return Double.isFinite(latitude) && Double.isFinite(longitude)
        && Math.abs(latitude) <= 90 && Math.abs(longitude) <= 180;
  }

  private static boolean recent(Location location) {
    return location != null && System.currentTimeMillis() - location.getTime() <= RECENT_MS;
  }

  // CLLocation reports -1 for an accuracy, course or speed it does not have
  private static JSONObject position(Location location) throws JSONException {
    return new JSONObject()
        .put("latitude", location.getLatitude())
        .put("longitude", location.getLongitude())
        .put("accuracy", location.hasAccuracy() ? location.getAccuracy() : -1)
        .put("altitude", location.hasAltitude() ? location.getAltitude() : 0)
        .put("altitudeAccuracy", location.hasVerticalAccuracy() ? location.getVerticalAccuracyMeters() : -1)
        .put("course", location.hasBearing() ? location.getBearing() : -1)
        .put("speed", location.hasSpeed() ? location.getSpeed() : -1)
        .put("timestamp", location.getTime());
  }

  private final class Watch implements LocationListener {
    final String channel;
    final boolean background;

    Watch(int id, boolean background) {
      this.channel = "@one/Location/" + id;
      this.background = background;
    }

    @Override public void onLocationChanged(Location location) {
      latest = location;
      try {
        emit.accept(channel, new JSONObject().put("position", position(location)).toString());
      } catch (JSONException ignored) {
        // a nonfinite reading has no JSON form
      }
    }

    @Override public void onProviderDisabled(String provider) {
      try {
        emit.accept(channel, new JSONObject().put("code", "E_LOCATION_UNAVAILABLE")
            .put("message", "Location.watchPosition: location services are off").toString());
      } catch (JSONException ignored) {
      }
    }
  }

  private static final class Region {
    final String identifier;
    final double latitude, longitude, radius;
    final boolean notifyOnEntry, notifyOnExit;
    final PendingIntent intent;
    String state = "unknown";

    Region(String identifier, double latitude, double longitude, double radius,
           boolean notifyOnEntry, boolean notifyOnExit, PendingIntent intent) {
      this.identifier = identifier;
      this.latitude = latitude;
      this.longitude = longitude;
      this.radius = radius;
      this.notifyOnEntry = notifyOnEntry;
      this.notifyOnExit = notifyOnExit;
      this.intent = intent;
    }

    JSONObject json() throws JSONException {
      return new JSONObject()
          .put("identifier", identifier)
          .put("center", new JSONObject().put("latitude", latitude).put("longitude", longitude))
          .put("radius", radius)
          .put("notifyOnEntry", notifyOnEntry)
          .put("notifyOnExit", notifyOnExit)
          .put("state", state);
    }
  }
}
