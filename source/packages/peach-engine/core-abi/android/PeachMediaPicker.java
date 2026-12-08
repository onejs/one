package dev.peach.core;

import android.Manifest;
import android.app.Activity;
import android.content.ClipData;
import android.content.ContentResolver;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.media.MediaMetadataRetriever;
import android.net.Uri;
import android.os.Build;
import android.provider.MediaStore;
import android.provider.OpenableColumns;
import android.webkit.MimeTypeMap;
import androidx.core.content.FileProvider;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachMediaPicker {
  private static final int PICK = 0x6101;
  private static final int CAMERA_PERMISSION = 0x6102;
  private static final String CAMERA_REQUESTED = "one.camera.requested";
  private static final String CANCELED = "{\"canceled\":true,\"assets\":null}";

  private final Activity activity;
  private final ExecutorService io = Executors.newSingleThreadExecutor();
  private Pick pending;
  private BiConsumer<String, String> permission;

  private static final class Pick {
    final boolean document;
    final int limit;
    final double quality;
    final File capture;
    final String mimeType;
    final BiConsumer<String, String> reply;

    Pick(boolean document, int limit, double quality, File capture, String mimeType,
        BiConsumer<String, String> reply) {
      this.document = document;
      this.limit = limit;
      this.quality = quality;
      this.capture = capture;
      this.mimeType = mimeType;
      this.reply = reply;
    }
  }

  PeachMediaPicker(Activity activity) { this.activity = activity; }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) throws Exception {
    switch (method) {
      case "getCameraPermissions":
        reply.accept(cameraPermission(), null);
        return;
      case "requestCameraPermissions":
        if (permission != null) {
          reply.accept(null, "E_IMAGE_PICKER_BUSY: Camera permission request is active");
          return;
        }
        JSONObject state = new JSONObject(cameraPermission());
        if (state.getBoolean("granted") || !state.getBoolean("canAskAgain")) {
          reply.accept(state.toString(), null);
          return;
        }
        activity.requestPermissions(new String[] {Manifest.permission.CAMERA}, CAMERA_PERMISSION);
        permission = reply;
        return;
      case "getDocument":
      case "launchLibrary":
      case "launchCamera":
        open(method, options, reply);
        return;
      default:
        reply.accept(null, "E_MEDIA_PICKER: Unknown method " + method);
    }
  }

  private String cameraPermission() throws JSONException {
    boolean declared = activity.getPackageManager().resolveContentProvider(
        activity.getPackageName() + ".one.capture", 0) != null;
    boolean granted = declared &&
        activity.checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED;
    boolean requested = activity.getPreferences(Activity.MODE_PRIVATE)
        .getBoolean(CAMERA_REQUESTED, false);
    return new JSONObject()
        .put("status", granted ? "granted" : requested || !declared ? "denied" : "undetermined")
        .put("granted", granted)
        .put("canAskAgain", declared && (granted || !requested ||
            activity.shouldShowRequestPermissionRationale(Manifest.permission.CAMERA)))
        .toString();
  }

  boolean onPermission(int code) throws JSONException {
    if (code != CAMERA_PERMISSION || permission == null) return false;
    BiConsumer<String, String> reply = permission;
    permission = null;
    activity.getPreferences(Activity.MODE_PRIVATE).edit().putBoolean(CAMERA_REQUESTED, true).apply();
    reply.accept(cameraPermission(), null);
    return true;
  }

  private void open(String method, JSONObject options, BiConsumer<String, String> reply)
      throws Exception {
    if (pending != null) {
      reply.accept(null, "E_MEDIA_PICKER_BUSY: Another picker is active");
      return;
    }
    if (options.optBoolean("allowsEditing")) {
      reply.accept(null, "E_IMAGE_PICKER_UNSUPPORTED: Cropping is unavailable on this host");
      return;
    }
    boolean document = method.equals("getDocument");
    boolean camera = method.equals("launchCamera");
    int limit = document ? (options.getBoolean("multiple") ? 0 : 1)
        : camera ? 1 : options.getInt("selectionLimit");
    JSONArray kinds = document ? options.getJSONArray("types") : options.getJSONArray("mediaTypes");
    boolean video = !document && kinds.length() == 1 && kinds.getString(0).equals("videos");
    String[] types = new String[kinds.length()];
    for (int i = 0; i < types.length; i++) {
      String kind = kinds.getString(i);
      types[i] = document ? kind : kind.equals("videos") ? "video/*" : "image/*";
    }

    Intent intent;
    File capture = null;
    String mime = null;
    if (camera) {
      if (!new JSONObject(cameraPermission()).getBoolean("granted")) {
        reply.accept(null, "E_IMAGE_PICKER_PERMISSION: Camera permission is required");
        return;
      }
      intent = new Intent(video ? MediaStore.ACTION_VIDEO_CAPTURE : MediaStore.ACTION_IMAGE_CAPTURE);
      File folder = new File(activity.getCacheDir(), "one-capture");
      Files.createDirectories(folder.toPath());
      capture = File.createTempFile("capture-", video ? ".mp4" : ".jpg", folder);
      try {
        Uri output = FileProvider.getUriForFile(activity, activity.getPackageName() + ".one.capture", capture);
        intent.putExtra(MediaStore.EXTRA_OUTPUT, output);
        intent.setClipData(ClipData.newRawUri("camera", output));
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
        if (video) {
          int duration = options.getInt("videoMaxDuration");
          if (duration > 0) intent.putExtra(MediaStore.EXTRA_DURATION_LIMIT, duration);
          intent.putExtra(MediaStore.EXTRA_VIDEO_QUALITY, options.getString("videoQuality").equals("high") ? 1 : 0);
        }
      } catch (Exception failure) {
        capture.delete();
        throw failure;
      }
      mime = video ? "video/mp4" : "image/jpeg";
    } else if (!document && Build.VERSION.SDK_INT >= 33) {
      intent = new Intent(MediaStore.ACTION_PICK_IMAGES);
      if (types.length == 1) intent.setType(types[0]);
      int maximum = MediaStore.getPickImagesMaxLimit();
      if (limit != 1)
        intent.putExtra(MediaStore.EXTRA_PICK_IMAGES_MAX, limit == 0 ? maximum : Math.min(limit, maximum));
    } else {
      intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
      intent.addCategory(Intent.CATEGORY_OPENABLE);
      intent.setType(types.length == 1 ? types[0] : "*/*");
      if (types.length > 1) intent.putExtra(Intent.EXTRA_MIME_TYPES, types);
      intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, limit != 1);
    }
    pending = new Pick(document, limit, options.optDouble("quality", 1), capture, mime, reply);
    try {
      activity.startActivityForResult(intent, PICK);
    } catch (RuntimeException failure) {
      pending = null;
      if (capture != null) capture.delete();
      throw failure;
    }
  }

  boolean onResult(int code, int result, Intent data) {
    if (code != PICK || pending == null) return false;
    Pick pick = pending;
    pending = null;
    if (result != Activity.RESULT_OK) {
      if (pick.capture != null) pick.capture.delete();
      pick.reply.accept(CANCELED, null);
      return true;
    }
    List<Uri> selected = new ArrayList<>();
    ClipData clips = data == null ? null : data.getClipData();
    if (clips != null) {
      for (int i = 0; i < clips.getItemCount(); i++) selected.add(clips.getItemAt(i).getUri());
    } else if (data != null && data.getData() != null) {
      selected.add(data.getData());
    }
    io.execute(() -> complete(pick, selected));
    return true;
  }

  private void complete(Pick pick, List<Uri> selected) {
    List<File> files = new ArrayList<>();
    try {
      JSONArray assets = new JSONArray();
      if (pick.capture != null && pick.capture.length() > 0) {
        files.add(pick.capture);
        assets.put(asset(pick, pick.capture, pick.capture.getName(), pick.mimeType));
      } else {
        int count = pick.limit == 0 ? selected.size() : Math.min(pick.limit, selected.size());
        for (int i = 0; i < count; i++) assets.put(cache(pick, selected.get(i), files));
      }
      if (assets.length() == 0) throw new IOException("The picker returned no files");
      pick.reply.accept(new JSONObject().put("canceled", false).put("assets", assets).toString(), null);
    } catch (Exception failure) {
      for (File file : files) file.delete();
      pick.reply.accept(null, "E_MEDIA_PICKER: " + failure.getMessage());
    } finally {
      if (pick.capture != null && !files.contains(pick.capture)) pick.capture.delete();
    }
  }

  private JSONObject cache(Pick pick, Uri uri, List<File> files) throws Exception {
    if (uri == null || !"content".equals(uri.getScheme())) throw new IOException("Invalid picked URI");
    if (activity.checkUriPermission(uri, android.os.Process.myPid(), android.os.Process.myUid(),
        Intent.FLAG_GRANT_READ_URI_PERMISSION) != PackageManager.PERMISSION_GRANTED
        && !uri.getAuthority().equals(activity.getPackageName() + ".one.capture")) {
      throw new IOException("The picker did not grant read access");
    }
    ContentResolver resolver = activity.getContentResolver();
    String name = null;
    try (Cursor cursor = resolver.query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
      if (cursor != null && cursor.moveToFirst()) name = cursor.getString(0);
    }
    String mime = resolver.getType(uri);
    String extension = mime == null ? null : MimeTypeMap.getSingleton().getExtensionFromMimeType(mime);
    File file = File.createTempFile("picked-", extension == null ? null : "." + extension, activity.getCacheDir());
    files.add(file);
    try (InputStream input = resolver.openInputStream(uri)) {
      if (input == null) throw new IOException("Could not read the picked file");
      Files.copy(input, file.toPath(), StandardCopyOption.REPLACE_EXISTING);
    }
    return asset(pick, file, name == null ? file.getName() : name, mime);
  }

  private JSONObject asset(Pick pick, File file, String name, String mime)
      throws IOException, JSONException {
    JSONObject result = new JSONObject().put("uri", Uri.fromFile(file).toString());
    if (pick.document)
      return result.put("name", name).put("size", file.length()).put("mimeType", mime);
    boolean video = mime != null && mime.startsWith("video/");
    int width = 0;
    int height = 0;
    if (video) {
      try (MediaMetadataRetriever metadata = new MediaMetadataRetriever()) {
        metadata.setDataSource(file.getPath());
        width = metadataInt(metadata, MediaMetadataRetriever.METADATA_KEY_VIDEO_WIDTH);
        height = metadataInt(metadata, MediaMetadataRetriever.METADATA_KEY_VIDEO_HEIGHT);
        int rotation = metadataInt(metadata, MediaMetadataRetriever.METADATA_KEY_VIDEO_ROTATION);
        if (rotation == 90 || rotation == 270) {
          int unrotatedWidth = width;
          width = height;
          height = unrotatedWidth;
        }
        int duration = metadataInt(metadata, MediaMetadataRetriever.METADATA_KEY_DURATION);
        if (duration > 0) result.put("duration", duration);
      }
    } else {
      BitmapFactory.Options bounds = new BitmapFactory.Options();
      bounds.inJustDecodeBounds = true;
      BitmapFactory.decodeFile(file.getPath(), bounds);
      width = Math.max(0, bounds.outWidth);
      height = Math.max(0, bounds.outHeight);
      if (width > 0 && pick.quality < 1 && "image/jpeg".equals(mime)) {
        Bitmap image = BitmapFactory.decodeFile(file.getPath());
        if (image != null) {
          try (FileOutputStream stream = new FileOutputStream(file)) {
            if (!image.compress(Bitmap.CompressFormat.JPEG, (int) Math.round(pick.quality * 100), stream))
              throw new IOException("Could not compress photo");
          } finally {
            image.recycle();
          }
        }
      }
    }
    return result.put("fileName", name).put("fileSize", file.length()).put("mimeType", mime)
        .put("width", width).put("height", height).put("type", video ? "video" : "image");
  }

  private static int metadataInt(MediaMetadataRetriever metadata, int key) {
    String value = metadata.extractMetadata(key);
    return value == null ? 0 : Integer.parseInt(value);
  }

  void close() {
    if (pending != null && pending.capture != null) pending.capture.delete();
    pending = null;
    permission = null;
    io.shutdown();
  }
}
