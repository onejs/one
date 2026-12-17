package dev.peach.core;

import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.UUID;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

// One.ShareTarget on Android: the activity takes ACTION_SEND and SEND_MULTIPLE
// for the types native.app.ios.shareExtension.accepts lists, and each share
// becomes a durable draft, with its files copied into app storage, until the
// app discards it. Android has no compose step, so a draft's text is the
// shared text and nothing is pending delivery.
final class PeachShareTarget {
  private final Context context;
  private final File root;

  PeachShareTarget(Context context) {
    this.context = context;
    root = new File(context.getFilesDir(), "one-share-target");
  }

  // a share that opened or reached the activity; its files copy off the main thread
  boolean receive(Intent intent) {
    if (intent == null) return false;
    String action = intent.getAction();
    if (!Intent.ACTION_SEND.equals(action) && !Intent.ACTION_SEND_MULTIPLE.equals(action)) return false;
    Intent share = new Intent(intent);
    // read once: the activity keeps its intent across recreation
    intent.setAction(null);
    new Thread(() -> keep(share, action), "one.share-target").start();
    return true;
  }

  // the typed extras getters need API 33; the minimum is 31
  @SuppressWarnings("deprecation")
  private void keep(Intent intent, String action) {
    String id = UUID.randomUUID().toString();
    File directory = new File(root, id);
    try {
      if (!directory.mkdirs()) throw new IOException("could not create the draft directory");
      JSONArray items = new JSONArray();
      CharSequence shared = intent.getCharSequenceExtra(Intent.EXTRA_TEXT);
      String text = shared == null ? "" : shared.toString().trim();
      if (!text.isEmpty()) {
        Uri url = Uri.parse(text);
        boolean web = ("http".equals(url.getScheme()) || "https".equals(url.getScheme()))
            && url.getHost() != null && !text.contains(" ");
        items.put(new JSONObject().put(web ? "url" : "text", text));
      }
      List<Uri> streams = new ArrayList<>();
      if (Intent.ACTION_SEND_MULTIPLE.equals(action)) {
        ArrayList<Uri> list = intent.getParcelableArrayListExtra(Intent.EXTRA_STREAM);
        if (list != null) streams.addAll(list);
      } else {
        Uri stream = intent.getParcelableExtra(Intent.EXTRA_STREAM);
        if (stream != null) streams.add(stream);
      }
      for (int index = 0; index < streams.size(); index++)
        items.put(new JSONObject().put("file", copy(streams.get(index), directory, index, intent.getType())));
      if (items.length() == 0) {
        delete(directory);
        return;
      }
      JSONObject draft = new JSONObject().put("id", id)
          .put("text", items.getJSONObject(0).has("text") ? text : "")
          .put("createdAt", System.currentTimeMillis())
          .put("items", items);
      try (OutputStream output = new FileOutputStream(new File(directory, "draft.json"))) {
        output.write(draft.toString().getBytes(StandardCharsets.UTF_8));
      }
    } catch (IOException | JSONException | SecurityException failure) {
      android.util.Log.e("One", "Could not keep a shared item", failure);
      delete(directory);
    }
  }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) throws JSONException {
    switch (method) {
      case "getDrafts": {
        JSONArray drafts = new JSONArray();
        File[] directories = root.listFiles();
        if (directories != null) {
          Arrays.sort(directories, (a, b) -> Long.compare(a.lastModified(), b.lastModified()));
          for (File directory : directories) {
            try (InputStream input = new FileInputStream(new File(directory, "draft.json"))) {
              drafts.put(new JSONObject(new String(readAll(input), StandardCharsets.UTF_8)));
            } catch (IOException | JSONException unreadable) {
              // a share still being written, or one cut short, has no draft yet
            }
          }
        }
        reply.accept(drafts.toString(), null);
        return;
      }
      case "discardDraft": {
        File directory = new File(root, options.getString("submissionId"));
        if (!directory.getParentFile().equals(root)) {
          reply.accept(null, "E_SHARE_TARGET_DISCARD: ShareTarget.discardDraft: invalid submission id");
          return;
        }
        delete(directory);
        reply.accept("null", null);
        return;
      }
      default:
        reply.accept(null, "E_NATIVE_SOURCE: Unknown ShareTarget method " + method);
    }
  }

  private JSONObject copy(Uri source, File directory, int index, String sharedType)
      throws IOException, JSONException {
    ContentResolver resolver = context.getContentResolver();
    String name = null;
    try (Cursor cursor = resolver.query(source, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
      if (cursor != null && cursor.moveToFirst() && !cursor.isNull(0)) name = cursor.getString(0);
    }
    if (name == null || name.isEmpty()) name = "item-" + (index + 1);
    String type = resolver.getType(source);
    if (type == null) type = sharedType == null ? "application/octet-stream" : sharedType;
    // the provider's name stays in the draft; the file takes a short name it can always have
    java.util.regex.Matcher extension = java.util.regex.Pattern.compile("\\.[A-Za-z0-9]{1,10}$").matcher(name);
    File target = new File(directory, index + (extension.find() ? extension.group() : ""));
    try (InputStream input = resolver.openInputStream(source);
         OutputStream output = new FileOutputStream(target)) {
      if (input == null) throw new IOException("the shared item could not be opened");
      byte[] chunk = new byte[16384];
      for (int read; (read = input.read(chunk)) != -1; ) output.write(chunk, 0, read);
    }
    return new JSONObject().put("url", Uri.fromFile(target).toString()).put("name", name)
        .put("mimeType", type).put("byteCount", target.length());
  }

  private static byte[] readAll(InputStream input) throws IOException {
    java.io.ByteArrayOutputStream bytes = new java.io.ByteArrayOutputStream();
    byte[] chunk = new byte[8192];
    for (int read; (read = input.read(chunk)) != -1; ) bytes.write(chunk, 0, read);
    return bytes.toByteArray();
  }

  private static void delete(File file) {
    File[] children = file.listFiles();
    if (children != null) for (File child : children) delete(child);
    file.delete();
  }
}
