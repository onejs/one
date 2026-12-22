package dev.peach.core;

import android.content.Context;
import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.ImageDecoder;
import android.graphics.drawable.Animatable;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.util.Base64;
import android.util.LruCache;
import android.util.SparseArray;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.Iterator;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.function.Consumer;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachImageLoader {
  interface Listener {
    void finish(int request, int width, int height, String error);
  }

  private interface Decode<T> {
    T run(InputStream input) throws IOException;
  }

  static final class Picture {
    final int width;
    final int height;
    final int bytes;
    final Bitmap bitmap;
    private final Drawable.ConstantState still;
    private final ImageDecoder.Source source;
    private Drawable prepared;

    Picture(Drawable drawable, ImageDecoder.Source source, int encodedBytes) {
      width = drawable.getIntrinsicWidth();
      height = drawable.getIntrinsicHeight();
      bitmap = drawable instanceof BitmapDrawable ? ((BitmapDrawable) drawable).getBitmap() : null;
      still = drawable instanceof Animatable ? null : drawable.getConstantState();
      this.source = still == null ? source : null;
      prepared = still == null ? drawable : null;
      bytes = (int) Math.min(Integer.MAX_VALUE, 4L * width * height
          + (still == null ? encodedBytes : 0));
    }

    Drawable take() {
      if (still != null) return still.newDrawable().mutate();
      Drawable drawable = prepared;
      prepared = null;
      return drawable;
    }
  }

  static final class LoadedPicture {
    final Picture picture;
    final byte[] encoded;
    // an svg android cannot decode, parsed for the core, which owns it once imageReady returns
    final long svg;

    LoadedPicture(Picture picture, byte[] encoded, long svg) {
      this.picture = picture;
      this.svg = svg;
      this.encoded = picture != null && picture.bitmap == null ? null : encoded;
    }
  }

  private final Context context;
  private final Resources resources;
  private final Listener listener;
  private final Handler main = new Handler(Looper.getMainLooper());
  private final ExecutorService executor = Executors.newFixedThreadPool(2);
  private final SparseArray<Future<?>> pending = new SparseArray<>();
  private boolean closed;
  private final LruCache<String, LoadedPicture> prefetched = new LruCache<String, LoadedPicture>(16 * 1024 * 1024) {
    @Override protected int sizeOf(String source, LoadedPicture image) {
      return (int) Math.min(Integer.MAX_VALUE, (long) image.picture.bytes +
          (image.encoded == null ? 0 : image.encoded.length));
    }
  };

  PeachImageLoader(Context context, Listener listener) {
    this.context = context.getApplicationContext();
    resources = context.getResources();
    this.listener = listener;
  }

  boolean isCached(String source) { return prefetched.get(source) != null; }

  void load(String source, Consumer<LoadedPicture> loaded) {
    LoadedPicture cached = prefetched.get(source);
    if (cached != null) {
      loaded.accept(cached);
      return;
    }
    executor.execute(() -> {
      LoadedPicture image;
      try {
        image = decode(source, new JSONObject(), input -> pictureOrSvg(readAll(input), source));
      } catch (IOException | IllegalArgumentException | SecurityException error) {
        image = null;
      }
      LoadedPicture result = image;
      main.post(() -> {
        if (!closed) loaded.accept(result);
        else if (result != null && result.svg != 0) PeachVector.releaseSvg(result.svg);
      });
    });
  }

  void prefetch(String source) {
    if (closed || source == null || source.isEmpty() || isCached(source)) return;
    executor.execute(() -> {
      if (closed || isCached(source)) return;
      try {
        LoadedPicture image = decode(source, new JSONObject(), PeachImageLoader::picture);
        if (!closed && !Thread.currentThread().isInterrupted()) prefetched.put(source, image);
      } catch (IOException | IllegalArgumentException | SecurityException ignored) {}
    });
  }

  void draw(Picture picture, Consumer<Drawable> display) {
    Drawable ready = picture.take();
    if (ready != null) {
      display.accept(ready);
      return;
    }
    executor.execute(() -> {
      try {
        Drawable drawable = ImageDecoder.decodeDrawable(picture.source);
        main.post(() -> {
          if (!closed) display.accept(drawable);
        });
      } catch (IOException error) {
        main.post(() -> {
          if (!closed) display.accept(null);
        });
      }
    });
  }

  void request(int id, String source, String serializedHeaders, boolean prefetch) {
    if (closed) throw new IllegalStateException("Android image loader is closed");
    JSONObject headers;
    try {
      headers = new JSONObject(serializedHeaders);
    } catch (JSONException error) {
      throw new IllegalArgumentException("Invalid Android image request headers", error);
    }
    pending.put(id, executor.submit(() -> {
      LoadedPicture cached = headers.length() == 0 ? prefetched.get(source) : null;
      if (cached != null) {
        complete(id, cached.picture.width, cached.picture.height, null);
        return;
      }
      try {
        if (prefetch) {
          LoadedPicture image = decode(source, headers, PeachImageLoader::picture);
          if (!Thread.currentThread().isInterrupted()) prefetched.put(source, image);
          complete(id, image.picture.width, image.picture.height, null);
        } else {
          BitmapFactory.Options options = new BitmapFactory.Options();
          options.inJustDecodeBounds = true;
          decode(source, headers, input -> BitmapFactory.decodeStream(input, null, options));
          if (options.outWidth <= 0 || options.outHeight <= 0)
            throw new IOException("Android could not decode the image");
          complete(id, options.outWidth, options.outHeight, null);
        }
      } catch (IOException | IllegalArgumentException | SecurityException error) {
        complete(id, 0, 0, "Android could not load the image");
      }
    }));
  }

  void abort(int request) {
    Future<?> task = pending.get(request);
    if (task == null) return;
    pending.remove(request);
    task.cancel(true);
  }

  void close() {
    closed = true;
    int[] cancelled = new int[pending.size()];
    for (int i = 0; i < cancelled.length; i++) {
      cancelled[i] = pending.keyAt(i);
      pending.valueAt(i).cancel(true);
    }
    pending.clear();
    executor.shutdownNow();
    prefetched.evictAll();
    for (int id : cancelled) listener.finish(id, 0, 0, "Android image request was cancelled");
  }

  private void complete(int request, int width, int height, String error) {
    main.post(() -> {
      if (pending.get(request) == null) return;
      pending.remove(request);
      listener.finish(request, width, height, error);
    });
  }

  private <T> T decode(String source, JSONObject headers, Decode<T> decoder) throws IOException {
    Uri uri = source.startsWith("/") ? Uri.fromFile(new File(source)) : Uri.parse(source);
    String scheme = uri.getScheme();
    if ("data".equals(scheme)) {
      return decoder.run(new ByteArrayInputStream(dataBytes(source)));
    }
    if ("http".equals(scheme) || "https".equals(scheme)) {
      HttpURLConnection connection = (HttpURLConnection) new URL(source).openConnection();
      try {
        connection.setConnectTimeout(15000);
        connection.setReadTimeout(15000);
        for (Iterator<String> keys = headers.keys(); keys.hasNext();) {
          String name = keys.next();
          connection.setRequestProperty(name, headers.optString(name));
        }
        try (InputStream input = connection.getInputStream()) {
          return decoder.run(input);
        }
      } finally {
        connection.disconnect();
      }
    }
    if ("file".equals(scheme) || "content".equals(scheme) || "android.resource".equals(scheme)) {
      try (InputStream input = context.getContentResolver().openInputStream(uri)) {
        if (input == null) throw new IOException("Android could not open the image");
        return decoder.run(input);
      }
    }
    throw new IOException("Unsupported Android image source");
  }

  private static LoadedPicture picture(InputStream input) throws IOException {
    return picture(readAll(input));
  }

  private static LoadedPicture picture(byte[] encoded) throws IOException {
    ImageDecoder.Source source = ImageDecoder.createSource(ByteBuffer.wrap(encoded));
    return new LoadedPicture(new Picture(ImageDecoder.decodeDrawable(source), source, encoded.length), encoded, 0);
  }

  // the core parses and draws what android cannot decode, an svg
  private LoadedPicture pictureOrSvg(byte[] encoded, String source) throws IOException {
    try {
      return picture(encoded);
    } catch (ImageDecoder.DecodeException undecodable) {
      long svg = PeachVector.decodeSvg(encoded, source);
      if (svg == 0) return new LoadedPicture(null, encoded, 0);
      int[] size = PeachVector.svgSize(svg);
      float density = resources.getDisplayMetrics().density;
      Bitmap bitmap = Bitmap.createBitmap(Math.max(1, Math.round(size[0] * density)),
          Math.max(1, Math.round(size[1] * density)), Bitmap.Config.ARGB_8888);
      boolean drawn = PeachVector.rasterSvg(svg, bitmap);
      return new LoadedPicture(drawn ? new Picture(new BitmapDrawable(resources, bitmap), null, 0) : null,
          encoded, svg);
    }
  }

  private static byte[] readAll(InputStream input) throws IOException {
    ByteArrayOutputStream bytes = new ByteArrayOutputStream();
    byte[] buffer = new byte[16384];
    int count;
    while ((count = input.read(buffer)) != -1) bytes.write(buffer, 0, count);
    return bytes.toByteArray();
  }

  private static byte[] dataBytes(String source) {
    int comma = source.indexOf(',');
    if (comma < 0) throw new IllegalArgumentException("Invalid Android image data URL");
    String data = source.substring(comma + 1);
    return source.substring(0, comma).endsWith(";base64") ? Base64.decode(data, Base64.DEFAULT)
        : Uri.decode(data).getBytes(StandardCharsets.UTF_8);
  }
}
