package dev.peach.core;

import android.app.Application;
import android.content.Context;
import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.ImageDecoder;
import android.graphics.drawable.Animatable;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.net.Uri;
import android.net.http.HttpResponseCache;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.Looper;
import android.util.Base64;
import android.util.LruCache;
import android.util.SparseArray;
import android.webkit.URLUtil;
import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.lang.ref.WeakReference;
import java.net.CacheRequest;
import java.net.CacheResponse;
import java.net.HttpURLConnection;
import java.net.ResponseCache;
import java.net.URI;
import java.net.URL;
import java.net.URLConnection;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.Iterator;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.Semaphore;
import java.util.function.Consumer;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachImageLoader {
  // as many as chromium asks one host for at once
  private static final int DOWNLOADS = 6;
  // what the ios image session keeps
  private static final long KEPT_BYTES = 50 * 1024 * 1024;
  private static boolean keepsImages;

  interface Listener {
    void finish(int request, int width, int height, String error);
  }

  private interface Cancellation { void cancel(); }

  private interface Decode<T> {
    T run(InputStream input) throws IOException;
  }

  // cancelled work stops at its next read. an interrupt that meets android's client while it writes its cache
  // turns that cache off for the process, so only work off the network gets one
  private static class Work {
    private volatile boolean cancelled;

    void cancel(Address address, Future<?> task) {
      cancelled = true;
      task.cancel(!address.isRemote());
    }

    void check() throws IOException {
      if (cancelled) throw new IOException("Android image request was cancelled");
    }
  }

  private static final class DownloadThread extends Thread {
    DownloadThread(Runnable task) { super(task); }
  }

  // android asks one cache for every request of the process. this one answers for images alone, so fonts and the
  // app's own requests go to their servers
  private static final class ImageResponses extends ResponseCache {
    private final HttpResponseCache kept;

    ImageResponses(HttpResponseCache kept) { this.kept = kept; }

    @Override public CacheResponse get(URI uri, String method, Map<String, List<String>> headers) throws IOException {
      if (!(Thread.currentThread() instanceof DownloadThread)) return null;
      CacheResponse found = kept.get(uri, method, headers);
      if (found != null || !headers.containsKey("Accept-Encoding")) return found;
      // android loses the encoding it asked for when the server spells vary in lower case
      Map<String, List<String>> plain = new HashMap<>(headers);
      plain.remove("Accept-Encoding");
      return kept.get(uri, method, plain);
    }

    @Override public CacheRequest put(URI uri, URLConnection connection) throws IOException {
      if (!(Thread.currentThread() instanceof DownloadThread)) return null;
      // android would keep such an image without the cookie it was given for
      String vary = String.valueOf(connection.getHeaderFields().get("Vary"));
      return vary.toLowerCase(Locale.ROOT).contains("cookie") ? null : kept.put(uri, connection);
    }
  }

  // data urls can be megabytes. sample the hash but compare every byte on a hit.
  static final class Address {
    private final byte[] bytes;
    private final int hash;

    Address(byte[] bytes) {
      this.bytes = bytes;
      int hash = bytes.length;
      for (int at = 0, step = bytes.length / 4096 + 1; at < bytes.length; at += step)
        hash = 31 * hash + bytes[at];
      this.hash = hash;
    }

    Address(String source) { this(source.getBytes(StandardCharsets.UTF_8)); }

    boolean isRemote() {
      return URLUtil.isNetworkUrl(new String(bytes, 0, Math.min(bytes.length, 8), StandardCharsets.UTF_8));
    }

    @Override public boolean equals(Object other) {
      return other instanceof Address && hash == ((Address) other).hash
          && Arrays.equals(bytes, ((Address) other).bytes);
    }

    @Override public int hashCode() { return hash; }
    @Override public String toString() { return new String(bytes, StandardCharsets.UTF_8); }
  }

  static final class Picture {
    final int width;
    final int height;
    private final long bytes;
    final Bitmap bitmap;
    private final Drawable.ConstantState still;
    private final ImageDecoder.Source source;
    private Drawable prepared;
    // the last size an svg was drawn at, which the rows of a list share
    private WeakReference<Bitmap> placed = new WeakReference<>(null);
    private float placedWidth, placedHeight;

    Picture(Drawable drawable, ImageDecoder.Source source, long sourceBytes) {
      width = drawable.getIntrinsicWidth();
      height = drawable.getIntrinsicHeight();
      bitmap = drawable instanceof BitmapDrawable ? ((BitmapDrawable) drawable).getBitmap() : null;
      still = drawable instanceof Animatable ? null : drawable.getConstantState();
      this.source = still == null ? source : null;
      prepared = still == null ? drawable : null;
      bytes = sourceBytes + (bitmap == null ? 4L * width * height : bitmap.getAllocationByteCount());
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
      this.encoded = (svg != 0 || (picture != null && picture.bitmap == null)) ? null : encoded;
    }

    long cacheBytes(Address address) {
      // like the ios cache, charge for the entry and its full key, which can be a data url
      return 128L + address.bytes.length + picture.bytes;
    }

    LoadedPicture retain() {
      return svg == 0 ? this : new LoadedPicture(picture, null, PeachVector.retainSvg(svg));
    }

    void release() {
      if (svg != 0) PeachVector.releaseSvg(svg);
    }
  }

  private final Context context;
  private final Resources resources;
  private final Listener listener;
  private final Handler main = new Handler(Looper.getMainLooper());
  private final ExecutorService executor = Executors.newFixedThreadPool(2);
  private final ExecutorService downloads = Executors.newFixedThreadPool(DOWNLOADS, DownloadThread::new);
  // downloaded images decode two at a time, so six large ones never unpack at once
  private final Semaphore decoding = new Semaphore(2);
  private final SparseArray<Cancellation> pending = new SparseArray<>();
  private final SparseArray<Cancellation> resourceLoads = new SparseArray<>();
  private final HashMap<Address, Load> loading = new HashMap<>();
  private boolean closed;
  private final LruCache<Address, LoadedPicture> prefetched = new LruCache<Address, LoadedPicture>(16 * 1024 * 1024) {
    @Override protected int sizeOf(Address address, LoadedPicture image) {
      return (int) image.cacheBytes(address);
    }
    @Override protected void entryRemoved(boolean evicted, Address key, LoadedPicture oldValue, LoadedPicture newValue) {
      oldValue.release();
    }
  };

  PeachImageLoader(Context context, Listener listener) {
    this.context = context.getApplicationContext();
    resources = context.getResources();
    this.listener = listener;
  }

  private Future<?> submit(Address address, Runnable work) {
    return (address.isRemote() ? downloads : executor).submit(work);
  }

  boolean isCached(Address address) {
    return prefetched.get(address) != null;
  }

  // one decode per source. only the worker reads bytes, the main looper owns
  // the queue, cache and each handoff of a native svg reference.
  private final class Load extends Work {
    final Address address;
    final ArrayList<Consumer<LoadedPicture>> receivers = new ArrayList<>();
    final Future<?> task;
    boolean keep;

    Load(Address address) {
      this.address = address;
      LoadedPicture cached = prefetched.get(address);
      if (cached != null) {
        task = null;
        LoadedPicture hit = cached.retain();
        main.post(() -> finish(hit));
        return;
      }
      task = submit(address, () -> {
        LoadedPicture image;
        try {
          String source = address.toString();
          byte[] encoded = imageBytes(source, this);
          decoding.acquireUninterruptibly();
          try {
            check();
            image = pictureOrSvg(encoded, source);
          } finally {
            decoding.release();
          }
        } catch (IOException | IllegalArgumentException | SecurityException error) {
          image = null;
        }
        LoadedPicture result = image;
        main.post(() -> finish(result));
      });
    }

    void finish(LoadedPicture image) {
      try {
        if (!loading.remove(address, this)) return;
        if (task != null && image != null && image.picture != null
            && image.cacheBytes(address) <= prefetched.maxSize()) {
          prefetched.put(address, image.retain());
        }
        for (Consumer<LoadedPicture> receiver : receivers) {
          if (closed) break;
          receiver.accept(image);
        }
      } finally {
        if (image != null) image.release();
      }
    }

    void remove(Consumer<LoadedPicture> receiver) {
      if (loading.get(address) != this) return;
      receivers.remove(receiver);
      if (receivers.isEmpty() && !keep) {
        loading.remove(address);
        if (task != null) cancel(address, task);
      }
    }

    void subscribe(SparseArray<Cancellation> index, int id, Consumer<LoadedPicture> receive) {
      class Subscription implements Cancellation, Consumer<LoadedPicture> {
        @Override public void accept(LoadedPicture image) {
          if (index.get(id) != this) return;
          index.remove(id);
          receive.accept(image);
        }

        @Override public void cancel() { remove(this); }
      }
      Subscription subscription = new Subscription();
      index.put(id, subscription);
      receivers.add(subscription);
    }
  }

  CancellationSignal loadDrawable(String source, Consumer<Drawable> display) {
    CancellationSignal signal = new CancellationSignal();
    if (closed) return signal;
    Load load = loading.computeIfAbsent(new Address(source), Load::new);
    Consumer<LoadedPicture> receiver = image -> {
      signal.setOnCancelListener(null);
      if (signal.isCanceled()) return;
      if (image == null || image.picture == null) display.accept(null);
      else draw(image.picture, drawable -> {
        if (!signal.isCanceled()) display.accept(drawable);
      });
    };
    load.receivers.add(receiver);
    signal.setOnCancelListener(() -> load.remove(receiver));
    return signal;
  }

  void load(int resource, Address address, Consumer<LoadedPicture> loaded) {
    if (closed) return;
    cancelLoad(resource);
    Load load = loading.computeIfAbsent(address, Load::new);
    Consumer<LoadedPicture> deliver = image -> loaded.accept(image == null ? null : image.retain());
    if (resource == 0) load.receivers.add(deliver);
    else load.subscribe(resourceLoads, resource, deliver);
  }

  private static void cancel(SparseArray<Cancellation> index, int id) {
    Cancellation cancel = index.get(id);
    if (cancel == null) return;
    index.remove(id);
    cancel.cancel();
  }

  void cancelLoad(int resource) {
    cancel(resourceLoads, resource);
  }

  void prefetch(Address address) {
    if (closed || address.bytes.length == 0 || isCached(address)) return;
    loading.computeIfAbsent(address, Load::new).keep = true;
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

  // draws an svg for the box it is placed in, so its viewBox keeps its ratio and its edges stay sharp.
  // takes ownership of the svg reference
  void drawSvg(Picture picture, long svg, float width, float height, Consumer<Drawable> display) {
    Bitmap shared = picture.placedWidth == width && picture.placedHeight == height ? picture.placed.get() : null;
    if (closed || shared != null) {
      PeachVector.releaseSvg(svg);
      if (shared != null) display.accept(new BitmapDrawable(resources, shared));
      return;
    }
    float scale = Math.min(resources.getDisplayMetrics().density, 4096 / Math.max(width, height));
    executor.execute(() -> {
      Bitmap bitmap;
      try {
        bitmap = Bitmap.createBitmap(Math.max(1, (int) Math.ceil(width * scale)),
            Math.max(1, (int) Math.ceil(height * scale)), Bitmap.Config.ARGB_8888);
        if (PeachVector.rasterSvg(svg, bitmap, width, height) < 0) return;
      } finally {
        PeachVector.releaseSvg(svg);
      }
      main.post(() -> {
        if (closed) return;
        picture.placed = new WeakReference<>(bitmap);
        picture.placedWidth = width;
        picture.placedHeight = height;
        display.accept(new BitmapDrawable(resources, bitmap));
      });
    });
  }

  void request(int id, Address address, String serializedHeaders, boolean prefetch) {
    if (closed) throw new IllegalStateException("Android image loader is closed");
    JSONObject headers;
    try {
      headers = new JSONObject(serializedHeaders);
    } catch (JSONException error) {
      throw new IllegalArgumentException("Invalid Android image request headers", error);
    }
    abort(id);
    if (headers.length() == 0 && (prefetch || loading.containsKey(address) || isCached(address))) {
      loading.computeIfAbsent(address, Load::new).subscribe(pending, id, image -> {
        if (image != null && image.svg != 0) {
          int[] size = PeachVector.svgSize(image.svg);
          finish(id, size[0], size[1]);
          return;
        }
        Picture picture = image == null ? null : image.picture;
        finish(id, picture == null ? 0 : picture.width, picture == null ? 0 : picture.height);
      });
      return;
    }
    // standalone size requests can stop at the header. custom headers must
    // neither read nor populate the URL-only cache.
    class Bounds extends Work implements Cancellation {
      final Future<?> task = submit(address, () -> {
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inJustDecodeBounds = true;
        try {
          Uri uri = uri(address.toString());
          byte[] bytes = "data".equalsIgnoreCase(uri.getScheme()) ? dataBytes(uri)
              : decode(uri, headers, this, input -> {
                // only a possible xml document needs the rest of the stream
                BufferedInputStream stream = new BufferedInputStream(input);
                stream.mark(1);
                int first = stream.read();
                stream.reset();
                if (first == '<' || first == 0xef || Character.isWhitespace(first)) return readAll(stream, this);
                BitmapFactory.decodeStream(stream, null, options);
                return null;
              });
          if (bytes != null) bounds(bytes, options);
        } catch (IOException | IllegalArgumentException | SecurityException error) {
          options.outWidth = options.outHeight = 0;
        }
        main.post(() -> {
          if (pending.get(id) != this) return;
          pending.remove(id);
          finish(id, options.outWidth, options.outHeight);
        });
      });

      @Override public void cancel() { cancel(address, task); }
    }
    pending.put(id, new Bounds());
  }

  private static void bounds(byte[] bytes, BitmapFactory.Options options) {
    BitmapFactory.decodeByteArray(bytes, 0, bytes.length, options);
    if (options.outWidth > 0 || Thread.currentThread().isInterrupted()) return;
    long svg = PeachVector.decodeSvg(bytes, "");
    if (svg == 0) return;
    try {
      int[] size = PeachVector.svgSize(svg);
      options.outWidth = size[0];
      options.outHeight = size[1];
    } finally {
      PeachVector.releaseSvg(svg);
    }
  }

  private void finish(int id, int width, int height) {
    if (width > 0 && height > 0) listener.finish(id, width, height, null);
    else listener.finish(id, 0, 0, "Android could not load the image");
  }

  void abort(int request) {
    cancel(pending, request);
  }

  void close() {
    closed = true;
    for (Load load : loading.values()) if (load.task != null) load.cancel(load.address, load.task);
    loading.clear();
    resourceLoads.clear();
    downloads.shutdown();
    executor.shutdownNow();
    prefetched.evictAll();
    int[] cancelled = new int[pending.size()];
    for (int i = 0; i < cancelled.length; i++) {
      cancelled[i] = pending.keyAt(i);
      pending.valueAt(i).cancel();
    }
    pending.clear();
    for (int id : cancelled) listener.finish(id, 0, 0, "Android image request was cancelled");
  }

  private Uri uri(String source) {
    if (source.startsWith("/")) return Uri.fromFile(new File(source));
    Uri uri = Uri.parse(source);
    return "res".equals(uri.getScheme())
        ? uri.buildUpon().scheme("android.resource").authority(context.getPackageName()).build() : uri;
  }

  private byte[] imageBytes(String source, Work work) throws IOException {
    Uri uri = uri(source);
    return "data".equalsIgnoreCase(uri.getScheme()) ? dataBytes(uri)
        : decode(uri, new JSONObject(), work, input -> readAll(input, work));
  }

  private static boolean sameOrigin(URL a, URL b) {
    int portA = a.getPort() >= 0 ? a.getPort() : a.getDefaultPort();
    int portB = b.getPort() >= 0 ? b.getPort() : b.getDefaultPort();
    return a.getProtocol().equalsIgnoreCase(b.getProtocol())
        && a.getHost().equalsIgnoreCase(b.getHost())
        && portA == portB;
  }

  private <T> T decode(Uri uri, JSONObject headers, Work work, Decode<T> decoder) throws IOException {
    String scheme = uri.getScheme();
    if ("http".equalsIgnoreCase(scheme) || "https".equalsIgnoreCase(scheme)) {
      keepImages(context);
      URL initial = new URL(uri.toString());
      URL current = initial;
      for (int hop = 0; hop <= 5; hop++) {
        work.check();
        HttpURLConnection connection = (HttpURLConnection) current.openConnection();
        try {
          // a cache tells answers apart by address alone
          if (headers.length() > 0) connection.setUseCaches(false);
          connection.setInstanceFollowRedirects(false);
          connection.setConnectTimeout(15000);
          connection.setReadTimeout(15000);
          boolean keepCredentials = sameOrigin(initial, current);
          for (Iterator<String> keys = headers.keys(); keys.hasNext();) {
            String name = keys.next();
            if (!keepCredentials && ("authorization".equalsIgnoreCase(name)
                || "cookie".equalsIgnoreCase(name)
                || "proxy-authorization".equalsIgnoreCase(name))) continue;
            connection.setRequestProperty(name, headers.optString(name));
          }
          int status = connection.getResponseCode();
          if (status == HttpURLConnection.HTTP_MOVED_PERM || status == HttpURLConnection.HTTP_MOVED_TEMP
              || status == HttpURLConnection.HTTP_SEE_OTHER || status == 307 || status == 308) {
            String location = connection.getHeaderField("Location");
            if (location == null || location.isEmpty() || hop == 5)
              throw new IOException("Android image redirect failed (" + status + ")");
            URL next = new URL(current, location);
            String nextScheme = next.getProtocol();
            if (!"http".equalsIgnoreCase(nextScheme) && !"https".equalsIgnoreCase(nextScheme))
              throw new IOException("Unsupported Android image redirect scheme: " + nextScheme);
            current = next;
            continue;
          }
          if (status < 200 || status >= 300)
            throw new IOException("Android image request failed (" + status + ")");
          try (InputStream input = connection.getInputStream()) {
            return decoder.run(input);
          }
        } finally {
          connection.disconnect();
        }
      }
      throw new IOException("Too many Android image redirects");
    }
    if ("asset".equals(scheme)) {
      String path = uri.getPath();
      if (path == null || !path.startsWith("/")) throw new IOException("Invalid Android asset URI");
      try (InputStream input = context.getAssets().open(path.substring(1))) {
        return decoder.run(input);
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

  // an image stays for as long as its headers say. an app that set its own cache keeps it
  private static void keepImages(Context context) {
    // android takes these two locks in this order when it installs a cache. holding both hides the bare one from
    // other requests until it answers for images alone
    synchronized (HttpResponseCache.class) {
      synchronized (ResponseCache.class) {
        if (keepsImages || ResponseCache.getDefault() != null) return;
        keepsImages = true;
        try {
          // two processes of an app must not share a folder
          File folder = new File(context.getCacheDir(), "one-images-" + Application.getProcessName());
          ResponseCache.setDefault(new ImageResponses(HttpResponseCache.install(folder, KEPT_BYTES)));
        } catch (IOException unavailable) {
          // images still load, each from its server
        }
      }
    }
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
      if (Thread.currentThread().isInterrupted()) return null;
      long svg = PeachVector.decodeSvg(encoded, source);
      if (svg == 0) return new LoadedPicture(null, encoded, 0);
      if (Thread.currentThread().isInterrupted()) {
        PeachVector.releaseSvg(svg);
        return null;
      }
      int[] size = PeachVector.svgSize(svg);
      double scale = resources.getDisplayMetrics().density;
      int maxSide = Math.max(size[0], size[1]);
      if (maxSide > 0 && maxSide * scale > 4096.0) scale = 4096.0 / maxSide;
      Bitmap bitmap = Bitmap.createBitmap(Math.max(1, (int) Math.ceil(size[0] * scale)),
          Math.max(1, (int) Math.ceil(size[1] * scale)), Bitmap.Config.ARGB_8888);
      long recordingBytes = PeachVector.rasterSvg(svg, bitmap, 0, 0);
      if (recordingBytes < 0) {
        bitmap.recycle();
        return new LoadedPicture(null, encoded, svg);
      }
      // estimate the parsed document by its source length and charge its retained recording separately.
      return new LoadedPicture(new Picture(new BitmapDrawable(resources, bitmap), null,
          encoded.length + recordingBytes), null, svg);
    }
  }

  private static byte[] readAll(InputStream input, Work work) throws IOException {
    ByteArrayOutputStream bytes = new ByteArrayOutputStream();
    byte[] buffer = new byte[16384];
    int count;
    while ((count = input.read(buffer)) != -1) {
      work.check();
      bytes.write(buffer, 0, count);
    }
    return bytes.toByteArray();
  }

  private static byte[] dataBytes(Uri uri) {
    String encoded = uri.getEncodedSchemeSpecificPart();
    int comma = encoded.indexOf(',');
    if (comma < 0) throw new IllegalArgumentException("Invalid Android image data URL");
    // percent escapes encode bytes, which need not be valid UTF-8.
    byte[] data = encoded.substring(comma + 1).getBytes(StandardCharsets.UTF_8);
    if (encoded.indexOf('%', comma + 1) >= 0) data = URLUtil.decode(data);
    int parameter = encoded.lastIndexOf(';', comma);
    boolean base64 = parameter >= 0 && encoded.substring(parameter + 1, comma).trim().equalsIgnoreCase("base64");
    return base64 ? Base64.decode(data, Base64.DEFAULT) : data;
  }
}
