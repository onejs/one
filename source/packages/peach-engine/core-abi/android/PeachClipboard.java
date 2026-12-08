package dev.peach.core;

import android.content.ClipData;
import android.content.ClipboardManager;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.util.Base64;
import androidx.core.content.FileProvider;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONObject;

final class PeachClipboard {
  private final PeachActivity activity;
  private final ClipboardManager clipboard;
  private final BiConsumer<String, String> emit;
  private final ExecutorService images = Executors.newSingleThreadExecutor();
  private final ClipboardManager.OnPrimaryClipChangedListener changed = this::notifyChanged;
  private boolean listening;
  private boolean closed;

  PeachClipboard(PeachActivity activity, BiConsumer<String, String> emit) {
    this.activity = activity;
    this.clipboard = activity.getSystemService(ClipboardManager.class);
    this.emit = emit;
  }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) {
    try {
      switch (method) {
        case "getString": {
          ClipData.Item item = primaryItem();
          String html = item == null ? null : item.getHtmlText();
          String text = "html".equals(options.optString("preferredFormat")) && html != null
              ? html : text(item);
          reply.accept(JSONObject.quote(text), null);
          break;
        }
        case "setString": {
          String value = options.getString("text");
          clipboard.setPrimaryClip("html".equals(options.optString("inputFormat"))
              ? ClipData.newHtmlText("text", value, value) : ClipData.newPlainText("text", value));
          reply.accept("true", null);
          break;
        }
        case "hasString":
          reply.accept(Boolean.toString(!text(primaryItem()).isEmpty()), null);
          break;
        case "getImage": {
          Uri uri = imageUri(primaryItem());
          if (uri == null) reply.accept("null", null);
          else images.execute(() -> readImage(uri, options, reply));
          break;
        }
        case "setImage": {
          String data = options.getString("data");
          images.execute(() -> writeImage(data, reply));
          break;
        }
        case "hasImage":
          reply.accept(Boolean.toString(imageUri(primaryItem()) != null), null);
          break;
        case "listen":
        case "unlisten":
          setListening("listen".equals(method));
          reply.accept("null", null);
          break;
        default:
          reply.accept(null, "E_NATIVE_SOURCE: Unknown Clipboard method");
      }
    } catch (Exception failure) {
      String code = "setString".equals(method) ? "SET" : method.startsWith("has") ? "HAS" : "GET";
      reply.accept(null, "E_CLIPBOARD_" + code + ": Clipboard." + method + ": " + failure.getMessage());
    }
  }

  private ClipData.Item primaryItem() {
    ClipData clip = clipboard.getPrimaryClip();
    return clip == null || clip.getItemCount() == 0 ? null : clip.getItemAt(0);
  }

  private String text(ClipData.Item item) {
    CharSequence value = item == null ? null : item.coerceToText(activity);
    return value == null ? "" : value.toString();
  }

  private Uri imageUri(ClipData.Item item) {
    Uri uri = item == null ? null : item.getUri();
    String type = uri == null ? null : activity.getContentResolver().getType(uri);
    return type != null && type.startsWith("image/") ? uri : null;
  }

  private void readImage(Uri uri, JSONObject options, BiConsumer<String, String> reply) {
    try (InputStream input = activity.getContentResolver().openInputStream(uri)) {
      Bitmap bitmap = input == null ? null : BitmapFactory.decodeStream(input);
      if (bitmap == null) {
        reply.accept("null", null);
        return;
      }
      try {
        boolean jpeg = "jpeg".equals(options.getString("format"));
        Bitmap.CompressFormat format = jpeg ? Bitmap.CompressFormat.JPEG : Bitmap.CompressFormat.PNG;
        int quality = jpeg ? (int) (options.optDouble("jpegQuality", 1.0) * 100) : 100;
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        if (!bitmap.compress(format, quality, bytes)) {
          reply.accept("null", null);
          return;
        }
        String mime = jpeg ? "image/jpeg" : "image/png";
        reply.accept(new JSONObject()
            .put("data", "data:" + mime + ";base64," + Base64.encodeToString(bytes.toByteArray(), Base64.NO_WRAP))
            .put("width", bitmap.getWidth())
            .put("height", bitmap.getHeight()).toString(), null);
      } finally {
        bitmap.recycle();
      }
    } catch (Exception failure) {
      reply.accept(null, "E_CLIPBOARD_IMAGE_GET: Clipboard.getImage: " + failure.getMessage());
    }
  }

  private void writeImage(String data, BiConsumer<String, String> reply) {
    File file = null;
    try {
      String payload = data.startsWith("data:") ? data.substring(data.indexOf(',') + 1) : data;
      byte[] bytes = Base64.decode(payload, Base64.DEFAULT);
      Bitmap bitmap = BitmapFactory.decodeByteArray(bytes, 0, bytes.length);
      if (bitmap == null) throw new IllegalArgumentException("not decodable image data");
      try {
        File directory = new File(activity.getCacheDir(), "one-clipboard");
        if (!directory.isDirectory() && !directory.mkdirs())
          throw new IOException("could not create the clipboard directory");
        file = File.createTempFile("image-", ".png", directory);
        try (FileOutputStream output = new FileOutputStream(file)) {
          if (!bitmap.compress(Bitmap.CompressFormat.PNG, 100, output))
            throw new IOException("could not encode the image");
        }
      } finally {
        bitmap.recycle();
      }
      File target = file;
      Uri uri = FileProvider.getUriForFile(activity, activity.getPackageName() + ".one.capture", target);
      activity.runOnUiThread(() -> {
        if (closed) {
          target.delete();
          return;
        }
        try {
          clipboard.setPrimaryClip(ClipData.newUri(activity.getContentResolver(), "image", uri));
          reply.accept("null", null);
        } catch (Exception failure) {
          target.delete();
          reply.accept(null, "E_CLIPBOARD_SET: Clipboard.setImage: " + failure.getMessage());
        }
      });
    } catch (Exception failure) {
      if (file != null) file.delete();
      reply.accept(null, "E_CLIPBOARD_SET: Clipboard.setImage: " + failure.getMessage());
    }
  }

  private void notifyChanged() {
    JSONArray types = new JSONArray();
    ClipData.Item item = primaryItem();
    if (!text(item).isEmpty()) types.put("plain-text");
    if (item != null && item.getHtmlText() != null) types.put("html");
    if (imageUri(item) != null) types.put("image");
    emit.accept("@one/Clipboard", types.toString());
  }

  private void setListening(boolean enabled) {
    if (enabled == listening) return;
    if (enabled) clipboard.addPrimaryClipChangedListener(changed);
    else clipboard.removePrimaryClipChangedListener(changed);
    listening = enabled;
  }

  void close() {
    closed = true;
    setListening(false);
    images.shutdownNow();
  }
}
