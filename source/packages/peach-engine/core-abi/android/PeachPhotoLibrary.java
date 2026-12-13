package dev.peach.core;

import android.Manifest;
import android.app.Activity;
import android.app.PendingIntent;
import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.ContentValues;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.media.ExifInterface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.MediaStore;
import android.webkit.MimeTypeMap;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.UUID;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

// One.PhotoLibrary on MediaStore. an asset's identifier is its content URI;
// favorites, deletes and content replacement go through the system consent
// dialog for media the app did not create, and saving needs no permission.
final class PeachPhotoLibrary {
  private static final int PERMISSION = 0x6109;
  private static final int CONSENT = 0x610a;
  private static final String SELECTED = "android.permission.READ_MEDIA_VISUAL_USER_SELECTED";
  private static final String[] READ = {
    Manifest.permission.READ_MEDIA_IMAGES, Manifest.permission.READ_MEDIA_VIDEO, SELECTED,
  };
  private static final Uri FILES = MediaStore.Files.getContentUri("external");
  private static final String VISUAL = MediaStore.Files.FileColumns.MEDIA_TYPE + " IN ("
      + MediaStore.Files.FileColumns.MEDIA_TYPE_IMAGE + "," + MediaStore.Files.FileColumns.MEDIA_TYPE_VIDEO + ")";
  private static final String NEWEST = "ifnull(" + MediaStore.MediaColumns.DATE_TAKEN + ","
      + MediaStore.MediaColumns.DATE_ADDED + "*1000) DESC";
  private static final String[] COLUMNS = {
    MediaStore.MediaColumns._ID, MediaStore.Files.FileColumns.MEDIA_TYPE, MediaStore.MediaColumns.WIDTH,
    MediaStore.MediaColumns.HEIGHT, MediaStore.MediaColumns.DURATION, MediaStore.MediaColumns.DATE_TAKEN,
    MediaStore.MediaColumns.DATE_ADDED, MediaStore.MediaColumns.IS_FAVORITE,
  };

  private final Activity activity;
  private final ContentResolver resolver;
  private final SharedPreferences preferences;
  private final ExecutorService work = Executors.newSingleThreadExecutor();
  private BiConsumer<String, String> pendingPermission;
  private Set<String> limitedBefore;
  private Runnable pendingConsent;
  private BiConsumer<String, String> consentReply;

  PeachPhotoLibrary(Activity activity) {
    this.activity = activity;
    resolver = activity.getContentResolver();
    preferences = activity.getSharedPreferences("one.photoLibrary", Activity.MODE_PRIVATE);
  }

  private static final class Failure extends Exception {
    Failure(String code, String message) {
      super("E_PHOTO_LIBRARY_" + code + ": PhotoLibrary." + message);
    }
  }

  // add needs no runtime permission on Android, only the config that declares it
  private boolean canAdd() {
    try {
      android.os.Bundle meta = activity.getPackageManager()
          .getApplicationInfo(activity.getPackageName(), PackageManager.GET_META_DATA).metaData;
      return meta != null && meta.getBoolean("one.photoLibrary.add");
    } catch (PackageManager.NameNotFoundException impossible) {
      return false;
    }
  }

  private boolean declaresRead() {
    try {
      PackageInfo info = activity.getPackageManager()
          .getPackageInfo(activity.getPackageName(), PackageManager.GET_PERMISSIONS);
      return info.requestedPermissions != null
          && Arrays.asList(info.requestedPermissions).contains(Manifest.permission.READ_MEDIA_IMAGES);
    } catch (PackageManager.NameNotFoundException impossible) {
      return false;
    }
  }

  private boolean granted(String permission) {
    return activity.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED;
  }

  private String readStatus() {
    if (granted(Manifest.permission.READ_MEDIA_IMAGES) && granted(Manifest.permission.READ_MEDIA_VIDEO))
      return "authorized";
    if (Build.VERSION.SDK_INT >= 34 && granted(SELECTED)) return "limited";
    if (!preferences.getBoolean("requested", false)) return "notDetermined";
    return activity.shouldShowRequestPermissionRationale(Manifest.permission.READ_MEDIA_IMAGES)
        ? "notDetermined" : "denied";
  }

  private boolean canRead() {
    String status = readStatus();
    return status.equals("authorized") || status.equals("limited");
  }

  String sync(String method, String options) {
    try {
      switch (method) {
        case "getAddPermissionStatus":
          return new JSONObject().put("value", canAdd() ? "authorized" : "denied").toString();
        case "getReadPermissionStatus":
          return new JSONObject().put("value", declaresRead() ? readStatus() : "denied").toString();
        default:
          return new JSONObject().put("error", "E_NATIVE_SOURCE: Unknown PhotoLibrary method " + method).toString();
      }
    } catch (JSONException impossible) {
      throw new IllegalStateException(impossible);
    }
  }

  void call(String method, JSONObject options, boolean resumed, BiConsumer<String, String> reply) {
    try {
      switch (method) {
        case "requestAddPermission":
          if (!canAdd()) throw new Failure("MANIFEST", "requestAddPermission: set native.app.photoLibrary.addOnly");
          reply.accept(JSONObject.quote("authorized"), null);
          return;
        case "requestReadPermission":
          if (!declaresRead()) throw new Failure("MANIFEST", "requestReadPermission: set native.app.photoLibrary.readWrite");
          request(reply, false);
          return;
        case "presentLimitedLibraryPicker":
          if (!declaresRead())
            throw new Failure("MANIFEST", "presentLimitedLibraryPicker: set native.app.photoLibrary.readWrite");
          if (!readStatus().equals("limited"))
            throw new Failure("PERMISSION", "presentLimitedLibraryPicker: limited Photos access is required");
          if (pendingPermission != null) throw new Failure("BUSY", "presentLimitedLibraryPicker: a picker is already open");
          request(reply, true);
          return;
        case "setFavorite":
        case "deleteAsset":
        case "replaceImageContent":
        case "replaceVideoContent":
          change(method, options, resumed, reply);
          return;
        default:
          work.execute(() -> {
            try {
              reply.accept(run(method, options), null);
            } catch (Failure failure) {
              reply.accept(null, failure.getMessage());
            } catch (Exception failure) {
              reply.accept(null, "E_PHOTO_LIBRARY_FAILED: PhotoLibrary." + method + ": " + failure.getMessage());
            }
          });
      }
    } catch (Failure failure) {
      reply.accept(null, failure.getMessage());
    } catch (JSONException failure) {
      reply.accept(null, "E_PHOTO_LIBRARY_INPUT: PhotoLibrary." + method + ": " + failure.getMessage());
    }
  }

  private void request(BiConsumer<String, String> reply, boolean picker) {
    if (pendingPermission != null) {
      reply.accept(null, "E_PHOTO_LIBRARY_BUSY: PhotoLibrary.requestReadPermission: a request is already open");
      return;
    }
    limitedBefore = picker ? visible() : null;
    pendingPermission = reply;
    preferences.edit().putBoolean("requested", true).apply();
    activity.requestPermissions(READ, PERMISSION);
  }

  boolean onPermission(int code) {
    if (code != PERMISSION || pendingPermission == null) return false;
    BiConsumer<String, String> reply = pendingPermission;
    Set<String> before = limitedBefore;
    pendingPermission = null;
    limitedBefore = null;
    if (before == null) {
      reply.accept(JSONObject.quote(readStatus()), null);
      return true;
    }
    work.execute(() -> {
      JSONArray added = new JSONArray();
      for (String identifier : visible()) if (!before.contains(identifier)) added.put(identifier);
      reply.accept(added.toString(), null);
    });
    return true;
  }

  private Set<String> visible() {
    Set<String> identifiers = new HashSet<>();
    try (Cursor cursor = resolver.query(FILES, COLUMNS, VISUAL, null, null)) {
      while (cursor != null && cursor.moveToNext()) identifiers.add(identifier(cursor));
    }
    return identifiers;
  }

  // edits of another app's media need the person's consent first
  private void change(String method, JSONObject options, boolean resumed, BiConsumer<String, String> reply)
      throws Failure, JSONException {
    Uri asset = readable(options.optString("identifier"), method);
    JSONObject info = info(asset, method);
    String code = method.equals("deleteAsset") ? "DELETE" : method.equals("setFavorite") ? "CHANGE" : "EDIT";
    Runnable apply;
    PendingIntent consent;
    List<Uri> uris = Collections.singletonList(asset);
    switch (method) {
      case "setFavorite": {
        boolean favorite = options.getBoolean("favorite");
        consent = MediaStore.createFavoriteRequest(resolver, uris, favorite);
        apply = () -> reply.accept("null", null);
        break;
      }
      case "deleteAsset":
        consent = MediaStore.createDeleteRequest(resolver, uris);
        apply = () -> reply.accept("null", null);
        break;
      default: {
        boolean image = method.equals("replaceImageContent");
        if (!info.getString("mediaType").equals(image ? "image" : "video"))
          throw new Failure("UNSUPPORTED", method + ": a writable " + (image ? "still image" : "video") + " is required");
        File source = file(options.optString("uri"), method);
        if (image && !uprightJpeg(source))
          throw new Failure("INPUT", method + ": an upright JPEG file is required");
        consent = MediaStore.createWriteRequest(resolver, uris);
        apply = () -> work.execute(() -> {
          try (InputStream input = new FileInputStream(source);
               OutputStream output = resolver.openOutputStream(asset, "wt")) {
            copy(input, output);
            reply.accept("null", null);
          } catch (IOException | SecurityException failure) {
            reply.accept(null, "E_PHOTO_LIBRARY_EDIT: PhotoLibrary." + method + ": " + failure.getMessage());
          }
        });
      }
    }
    if (pendingConsent != null) throw new Failure("BUSY", method + ": another change is waiting for consent");
    if (!resumed) throw new Failure(code, method + ": the app must be in the foreground");
    pendingConsent = apply;
    consentReply = (result, error) -> reply.accept(null,
        "E_PHOTO_LIBRARY_" + code + ": PhotoLibrary." + method + ": the change was declined");
    try {
      activity.startIntentSenderForResult(consent.getIntentSender(), CONSENT, null, 0, 0, 0);
    } catch (android.content.IntentSender.SendIntentException failure) {
      pendingConsent = null;
      consentReply = null;
      throw new Failure(code, method + ": " + failure.getMessage());
    }
  }

  boolean onResult(int code, int result) {
    if (code != CONSENT || pendingConsent == null) return false;
    Runnable apply = pendingConsent;
    BiConsumer<String, String> declined = consentReply;
    pendingConsent = null;
    consentReply = null;
    if (result == Activity.RESULT_OK) apply.run();
    else declined.accept(null, null);
    return true;
  }

  private String run(String method, JSONObject options) throws Exception {
    switch (method) {
      case "listAssets": {
        requireRead(method);
        int[] page = page(options, method);
        return page(null, page).toString();
      }
      case "getAsset":
        return info(readable(options.optString("identifier"), method), method).toString();
      case "exportOriginalAsset":
      case "exportCurrentImage":
      case "exportCurrentVideo": {
        Uri asset = readable(options.optString("identifier"), method);
        JSONObject info = info(asset, method);
        String type = info.getString("mediaType");
        if ((method.equals("exportCurrentImage") && !type.equals("image"))
            || (method.equals("exportCurrentVideo") && !type.equals("video")))
          throw new Failure("UNSUPPORTED", method + ": the asset is not " + (type.equals("image") ? "a video" : "an image"));
        String mime = resolver.getType(asset);
        String extension = mime == null ? null : MimeTypeMap.getSingleton().getExtensionFromMimeType(mime);
        File directory = new File(activity.getCacheDir(), "OnePhotoLibrary");
        if (!directory.isDirectory() && !directory.mkdirs())
          throw new Failure("RESOURCE", method + ": could not create the export directory");
        File target = new File(directory, UUID.randomUUID() + (extension == null ? "" : "." + extension));
        try (InputStream input = resolver.openInputStream(asset); OutputStream output = new FileOutputStream(target)) {
          if (input == null) throw new Failure("RESOURCE", method + ": the asset could not be read");
          copy(input, output);
        }
        return JSONObject.quote(Uri.fromFile(target).toString());
      }
      case "saveImage":
      case "saveVideo": {
        if (!canAdd() && !declaresRead())
          throw new Failure("MANIFEST", method + ": set native.app.photoLibrary.addOnly or readWrite");
        File source = file(options.optString("uri"), method);
        boolean image = method.equals("saveImage");
        String extension = MimeTypeMap.getFileExtensionFromUrl(Uri.fromFile(source).toString()).toLowerCase();
        String mime = MimeTypeMap.getSingleton().getMimeTypeFromExtension(extension);
        if (mime == null || !mime.startsWith(image ? "image/" : "video/"))
          throw new Failure("INPUT", method + ": " + (image ? "an image" : "a video") + " file is required");
        ContentValues values = new ContentValues();
        values.put(MediaStore.MediaColumns.DISPLAY_NAME, source.getName());
        values.put(MediaStore.MediaColumns.MIME_TYPE, mime);
        values.put(MediaStore.MediaColumns.RELATIVE_PATH, image ? "Pictures" : "Movies");
        values.put(MediaStore.MediaColumns.IS_PENDING, 1);
        Uri collection = image ? MediaStore.Images.Media.EXTERNAL_CONTENT_URI : MediaStore.Video.Media.EXTERNAL_CONTENT_URI;
        Uri created = resolver.insert(collection, values);
        if (created == null) throw new Failure("SAVE", method + ": the media library did not create an asset");
        try (InputStream input = new FileInputStream(source); OutputStream output = resolver.openOutputStream(created)) {
          copy(input, output);
        } catch (IOException failure) {
          resolver.delete(created, null, null);
          throw new Failure("SAVE", method + ": " + failure.getMessage());
        }
        ContentValues done = new ContentValues();
        done.put(MediaStore.MediaColumns.IS_PENDING, 0);
        resolver.update(created, done, null, null);
        return JSONObject.quote(ContentUris.withAppendedId(collection, ContentUris.parseId(created)).toString());
      }
      case "revertAssetContent":
        readable(options.optString("identifier"), method);
        throw new Failure("UNSUPPORTED", method + ": Android keeps no original after an edit");
      case "listAlbums":
        page(options, method);
        return new JSONObject().put("albums", new JSONArray()).put("totalCount", 0).toString();
      case "getAlbum":
      case "createAlbum":
      case "renameAlbum":
      case "listAlbumAssets":
      case "addAssetToAlbum":
      case "removeAssetFromAlbum":
      case "deleteAlbum":
        throw new Failure("UNAVAILABLE", method + ": Android has no photo albums");
      default:
        throw new Failure("INPUT", method + ": unknown method");
    }
  }

  private void requireRead(String method) throws Failure {
    if (!declaresRead()) throw new Failure("MANIFEST", method + ": set native.app.photoLibrary.readWrite");
    if (!canRead()) throw new Failure("PERMISSION", method + ": Photos read permission is required");
  }

  private Uri readable(String identifier, String method) throws Failure {
    requireRead(method);
    if (identifier.trim().isEmpty()) throw new Failure("INPUT", method + ": identifier is required");
    Uri uri = Uri.parse(identifier);
    if (!"content".equals(uri.getScheme()) || !MediaStore.AUTHORITY.equals(uri.getAuthority()))
      throw new Failure("NOT_FOUND", method + ": asset was not found");
    return uri;
  }

  private JSONObject info(Uri asset, String method) throws Failure {
    long id;
    try {
      id = ContentUris.parseId(asset);
    } catch (RuntimeException invalid) {
      throw new Failure("NOT_FOUND", method + ": asset was not found");
    }
    try (Cursor cursor = resolver.query(FILES, COLUMNS, VISUAL + " AND " + MediaStore.MediaColumns._ID + "=?",
        new String[] {String.valueOf(id)}, null)) {
      if (cursor == null || !cursor.moveToFirst()) throw new Failure("NOT_FOUND", method + ": asset was not found");
      return asset(cursor);
    } catch (JSONException impossible) {
      throw new IllegalStateException(impossible);
    }
  }

  private static int[] page(JSONObject options, String method) throws Failure {
    double offset = options.optDouble("offset", 0), limit = options.optDouble("limit", 50);
    if (!(offset >= 0 && offset <= 1_000_000 && Math.rint(offset) == offset
        && limit >= 1 && limit <= 100 && Math.rint(limit) == limit))
      throw new Failure("INPUT", method + ": offset must be 0..1000000 and limit must be 1..100 integers");
    return new int[] {(int) offset, (int) limit};
  }

  private JSONObject page(String selection, int[] page) throws JSONException {
    Bundle query = new Bundle();
    query.putString(ContentResolver.QUERY_ARG_SQL_SELECTION, selection == null ? VISUAL : VISUAL + " AND " + selection);
    query.putString(ContentResolver.QUERY_ARG_SQL_SORT_ORDER, NEWEST);
    JSONArray assets = new JSONArray();
    int total = 0;
    try (Cursor count = resolver.query(FILES, new String[] {MediaStore.MediaColumns._ID}, query, null)) {
      if (count != null) total = count.getCount();
    }
    query.putInt(ContentResolver.QUERY_ARG_OFFSET, page[0]);
    query.putInt(ContentResolver.QUERY_ARG_LIMIT, page[1]);
    try (Cursor cursor = resolver.query(FILES, COLUMNS, query, null)) {
      while (cursor != null && cursor.moveToNext()) assets.put(asset(cursor));
    }
    return new JSONObject().put("assets", assets).put("totalCount", total);
  }

  private static String identifier(Cursor cursor) {
    Uri collection = cursor.getInt(1) == MediaStore.Files.FileColumns.MEDIA_TYPE_VIDEO
        ? MediaStore.Video.Media.EXTERNAL_CONTENT_URI : MediaStore.Images.Media.EXTERNAL_CONTENT_URI;
    return ContentUris.withAppendedId(collection, cursor.getLong(0)).toString();
  }

  private static JSONObject asset(Cursor cursor) throws JSONException {
    boolean video = cursor.getInt(1) == MediaStore.Files.FileColumns.MEDIA_TYPE_VIDEO;
    JSONObject asset = new JSONObject().put("identifier", identifier(cursor))
        .put("mediaType", video ? "video" : "image")
        .put("width", cursor.getInt(2)).put("height", cursor.getInt(3))
        .put("durationMs", video ? cursor.getLong(4) : 0)
        .put("isFavorite", cursor.getInt(7) != 0).put("isLivePhoto", false);
    if (!cursor.isNull(5)) asset.put("creationDateMs", cursor.getLong(5));
    else if (!cursor.isNull(6)) asset.put("creationDateMs", cursor.getLong(6) * 1000);
    return asset;
  }

  private static File file(String uri, String method) throws Failure {
    Uri parsed = Uri.parse(uri);
    if (!"file".equals(parsed.getScheme()) || parsed.getPath() == null
        || (parsed.getHost() != null && !parsed.getHost().isEmpty() && !parsed.getHost().equals("localhost"))
        || parsed.getQuery() != null || parsed.getFragment() != null)
      throw new Failure("URI", method + ": an existing file:// URI is required");
    File file = new File(parsed.getPath());
    if (!file.isFile()) throw new Failure("FILE", method + ": file does not exist");
    return file;
  }

  private static boolean uprightJpeg(File file) {
    try (InputStream input = new FileInputStream(file)) {
      byte[] head = new byte[3];
      if (input.read(head) != 3 || (head[0] & 0xff) != 0xff || (head[1] & 0xff) != 0xd8 || (head[2] & 0xff) != 0xff)
        return false;
      return new ExifInterface(file.getPath())
          .getAttributeInt(ExifInterface.TAG_ORIENTATION, ExifInterface.ORIENTATION_NORMAL) <= ExifInterface.ORIENTATION_NORMAL;
    } catch (IOException unreadable) {
      return false;
    }
  }

  private static void copy(InputStream input, OutputStream output) throws IOException {
    byte[] chunk = new byte[65536];
    for (int read; (read = input.read(chunk)) != -1; ) output.write(chunk, 0, read);
  }
}
