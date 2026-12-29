package dev.peach.core;

import android.graphics.Typeface;
import android.net.Uri;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.URL;
import java.net.URLConnection;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.BiConsumer;
import org.json.JSONObject;

final class PeachFonts {
  // survives activity recreation without holding an activity reference
  static final class Registry {
    private final Map<String, ArrayList<Typeface>> families = new HashMap<>();
    private final Map<String, Typeface> resolved = new HashMap<>();

    synchronized boolean isLoaded(String family) {
      return families.containsKey(family);
    }

    synchronized Typeface resolve(String family, int weight, boolean italic) {
      String key = (family == null ? "" : family) + '\0' + weight + (italic ? 'I' : 'N');
      Typeface cached = resolved.get(key);
      if (cached != null) return cached;
      Typeface registered = null;
      int best = Integer.MAX_VALUE;
      ArrayList<Typeface> faces = families.get(family);
      if (faces != null) for (Typeface face : faces) {
        int distance = Math.abs(face.getWeight() - weight) + (face.isItalic() == italic ? 0 : 1000);
        if (distance < best) {
          registered = face;
          best = distance;
        }
      }
      Typeface face = registered == null
          ? PeachText.systemTypeface(family, weight, italic)
          : PeachText.styledTypeface(registered, weight, italic);
      resolved.put(key, face);
      return face;
    }

    synchronized void put(String family, Typeface typeface) {
      ArrayList<Typeface> faces = families.computeIfAbsent(family, ignored -> new ArrayList<>());
      faces.removeIf(face -> face.getWeight() == typeface.getWeight() && face.isItalic() == typeface.isItalic());
      faces.add(typeface);
      resolved.clear();
    }
  }

  private final PeachActivity activity;
  private final Registry registry;
  private final ExecutorService downloads = Executors.newSingleThreadExecutor();

  PeachFonts(PeachActivity activity, Registry registry) {
    this.activity = activity;
    this.registry = registry;
  }

  boolean isLoaded(String family) {
    return registry.isLoaded(family);
  }

  void close() {
    downloads.shutdownNow();
  }

  Typeface resolve(String family, int weight, boolean italic) {
    return registry.resolve(family, weight, italic);
  }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) {
    if (!"load".equals(method)) {
      reply.accept(null, "E_NATIVE_SOURCE: Unknown Fonts method");
      return;
    }
    try {
      String family = options.getString("name");
      if (family.trim().isEmpty()) throw new IllegalArgumentException("expected a font name");
      if (isLoaded(family)) {
        reply.accept("false", null);
        return;
      }
      Uri uri = Uri.parse(options.getString("uri")).normalizeScheme();
      if ("http".equals(uri.getScheme()) || "https".equals(uri.getScheme())) {
        downloads.execute(() -> download(family, uri, reply));
        return;
      }
      register(family, uri);
      reply.accept("true", null);
    } catch (Exception failure) {
      reply.accept(null, "E_FONTS_LOAD: " + failure.getMessage());
    }
  }

  private void download(String family, Uri uri, BiConsumer<String, String> reply) {
    try {
      URLConnection connection = new URL(uri.toString()).openConnection();
      connection.setConnectTimeout(10000);
      connection.setReadTimeout(10000);
      byte[] bytes = readFont(connection.getInputStream());
      Typeface typeface = typefaceFromBytes(bytes);
      activity.runOnUiThread(() -> {
        try {
          if (isLoaded(family)) {
            reply.accept("false", null);
            return;
          }
          register(family, typeface, bytes);
          reply.accept("true", null);
        } catch (IOException failure) {
          reply.accept(null, "E_FONTS_LOAD: " + failure.getMessage());
        }
      });
    } catch (IOException | IllegalArgumentException failure) {
      reply.accept(null, "E_FONTS_LOAD: " + failure.getMessage());
    }
  }

  private void register(String family, Uri uri) throws IOException {
    String scheme = uri.getScheme();
    String path = uri.getPath();
    if (path == null || path.isEmpty()) throw new IOException("expected a font path");
    Typeface typeface;
    byte[] bytes;
    if ("file".equals(scheme)) {
      typeface = Typeface.createFromFile(path);
      bytes = readFont(new FileInputStream(path));
    } else if ("asset".equals(scheme)) {
      String asset = path.substring(1);
      typeface = Typeface.createFromAsset(activity.getAssets(), asset);
      bytes = readFont(activity.getAssets().open(asset));
    } else if ("content".equals(scheme)) {
      bytes = readFont(activity.getContentResolver().openInputStream(uri));
      typeface = typefaceFromBytes(bytes);
    } else {
      throw new IOException("expected a file, asset or content URI");
    }
    register(family, typeface, bytes);
  }

  private Typeface typefaceFromBytes(byte[] bytes) throws IOException {
    File cached = File.createTempFile("one-font-", ".font", activity.getCacheDir());
    try {
      try (FileOutputStream output = new FileOutputStream(cached)) {
        output.write(bytes);
      }
      return Typeface.createFromFile(cached);
    } finally {
      cached.delete();
    }
  }

  void registerBundled() {
    String[] fonts;
    try {
      fonts = activity.getAssets().list("fonts");
    } catch (IOException failure) {
      android.util.Log.w("One", "Could not list bundled fonts", failure);
      return;
    }
    if (fonts == null) return;
    for (String file : fonts) {
      String lower = file.toLowerCase(java.util.Locale.ROOT);
      if (!lower.endsWith(".ttf") && !lower.endsWith(".otf")) continue;
      String path = "fonts/" + file;
      try {
        Typeface typeface = Typeface.createFromAsset(activity.getAssets(), path);
        String name = activity.registerFontAsset(path);
        if (name == null) throw new IOException("missing font family");
        registry.put(name, typeface);
      } catch (IOException | RuntimeException failure) {
        android.util.Log.w("One", "Could not load " + path, failure);
      }
    }
  }

  private void register(String family, Typeface typeface, byte[] bytes) throws IOException {
    if (!activity.registerInlineFont(family, bytes)) throw new IOException("could not register the font");
    registry.put(family, typeface);
  }

  private static byte[] readFont(InputStream input) throws IOException {
    if (input == null) throw new IOException("could not open font content");
    try (InputStream font = input; ByteArrayOutputStream output = new ByteArrayOutputStream()) {
      byte[] buffer = new byte[8192];
      int count;
      while ((count = font.read(buffer)) != -1) output.write(buffer, 0, count);
      return output.toByteArray();
    }
  }
}
