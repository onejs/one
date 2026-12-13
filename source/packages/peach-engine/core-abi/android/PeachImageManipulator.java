package dev.peach.core;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.ImageDecoder;
import android.graphics.Matrix;
import android.net.Uri;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.UUID;
import java.util.function.BiConsumer;
import org.json.JSONException;
import org.json.JSONObject;

// One.ImageManipulator: decodes with the file's orientation applied, then
// crops, resizes, rotates and flips in that order and encodes into the cache,
// with the same limits and failures as iOS.
final class PeachImageManipulator {
  private final File folder;

  PeachImageManipulator(Context context) {
    folder = new File(context.getCacheDir(), "OneImageManipulator");
  }

  void call(String method, JSONObject options, BiConsumer<String, String> reply) {
    if (!"transform".equals(method)) {
      reply.accept(null, "E_NATIVE_SOURCE: Unknown ImageManipulator method " + method);
      return;
    }
    new Thread(() -> {
      try {
        reply.accept(render(options.getString("uri"), options.getJSONObject("options")).toString(), null);
      } catch (Problem problem) {
        reply.accept(null, problem.getMessage());
      } catch (IOException | JSONException | RuntimeException failure) {
        reply.accept(null, "E_IMAGE_FAILED: ImageManipulator.transform: " + failure.getMessage());
      }
    }, "one.image-manipulator").start();
  }

  private static final class Problem extends Exception {
    Problem(String code, String message) {
      super(code + ": ImageManipulator.transform: " + message);
    }
  }

  private static Problem input(String message) {
    return new Problem("E_IMAGE_INPUT", message);
  }

  private JSONObject render(String uri, JSONObject options) throws Problem, IOException, JSONException {
    Uri parsed = Uri.parse(uri);
    String host = parsed.getHost();
    if (!"file".equals(parsed.getScheme()) || parsed.getPath() == null || !parsed.getPath().startsWith("/")
        || (host != null && !host.isEmpty() && !host.equals("localhost"))
        || parsed.getQuery() != null || parsed.getFragment() != null)
      throw new Problem("E_IMAGE_URI", "an absolute file:// URI is required");
    File source = new File(parsed.getPath());
    if (!source.isFile()) throw new Problem("E_IMAGE_FILE", "file does not exist");
    Bitmap image;
    try {
      image = ImageDecoder.decodeBitmap(ImageDecoder.createSource(source),
          (decoder, info, decoded) -> decoder.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE));
    } catch (IOException failure) {
      throw new Problem("E_IMAGE_DECODE", "source is not a supported image");
    }
    int width = image.getWidth(), height = image.getHeight();

    JSONObject crop = options.optJSONObject("crop");
    if (crop != null) {
      int x = pixelSize(crop.getDouble("x"), "crop.x", true);
      int y = pixelSize(crop.getDouble("y"), "crop.y", true);
      int cropWidth = pixelSize(crop.getDouble("width"), "crop.width", false);
      int cropHeight = pixelSize(crop.getDouble("height"), "crop.height", false);
      if (x > width || y > height || cropWidth > width - x || cropHeight > height - y)
        throw input("crop must fit inside the source image");
      image = Bitmap.createBitmap(image, x, y, cropWidth, cropHeight);
      width = cropWidth;
      height = cropHeight;
    }

    JSONObject resize = options.optJSONObject("resize");
    if (resize != null) {
      boolean hasWidth = resize.has("width"), hasHeight = resize.has("height");
      if (!hasWidth && !hasHeight) throw input("resize needs a width or height");
      Integer requestedWidth = hasWidth ? pixelSize(resize.getDouble("width"), "resize.width", false) : null;
      Integer requestedHeight = hasHeight ? pixelSize(resize.getDouble("height"), "resize.height", false) : null;
      int targetWidth = requestedWidth != null ? requestedWidth
          : Math.max(1, (int) Math.round((double) width * requestedHeight / height));
      int targetHeight = requestedHeight != null ? requestedHeight
          : Math.max(1, (int) Math.round((double) height * targetWidth / width));
      checkOutputSize(targetWidth, targetHeight);
      image = Bitmap.createScaledBitmap(image, targetWidth, targetHeight, true);
      width = targetWidth;
      height = targetHeight;
    }

    Matrix matrix = new Matrix();
    if (options.has("rotate")) {
      double rotate = options.getDouble("rotate");
      if (!(rotate == 0 || rotate == 90 || rotate == 180 || rotate == 270))
        throw input("rotate must be 0, 90, 180, or 270 degrees");
      // iOS rotates counterclockwise by the angle
      matrix.postRotate((float) -rotate);
    }
    String flip = options.optString("flip", "");
    if (flip.equals("horizontal")) matrix.postScale(-1, 1);
    else if (flip.equals("vertical")) matrix.postScale(1, -1);
    if (!matrix.isIdentity()) {
      image = Bitmap.createBitmap(image, 0, 0, width, height, matrix, true);
      width = image.getWidth();
      height = image.getHeight();
    }

    String format = options.getString("format");
    Bitmap.CompressFormat encoding;
    String extension;
    int quality;
    switch (format) {
      case "jpeg":
      case "webp": {
        double value = options.has("quality") ? options.getDouble("quality") : 0.9;
        if (!(value >= 0 && value <= 1)) throw input("quality must be between 0 and 1");
        quality = (int) Math.round(value * 100);
        encoding = format.equals("jpeg") ? Bitmap.CompressFormat.JPEG : Bitmap.CompressFormat.WEBP_LOSSY;
        extension = format.equals("jpeg") ? "jpg" : "webp";
        break;
      }
      case "png":
        if (options.has("quality")) throw input("quality applies only to JPEG or WebP");
        quality = 100;
        encoding = Bitmap.CompressFormat.PNG;
        extension = "png";
        break;
      default:
        throw input("format must be jpeg, png, or webp");
    }
    checkOutputSize(width, height);
    if (!folder.isDirectory() && !folder.mkdirs()) throw new Problem("E_IMAGE_ENCODE", "encoding failed");
    File destination = new File(folder, UUID.randomUUID() + "." + extension);
    try (FileOutputStream stream = new FileOutputStream(destination)) {
      if (!image.compress(encoding, quality, stream)) throw new Problem("E_IMAGE_ENCODE", "encoding failed");
    }
    return new JSONObject()
        .put("uri", Uri.fromFile(destination).toString())
        .put("width", width)
        .put("height", height)
        .put("size", destination.length());
  }

  private static int pixelSize(double value, String name, boolean allowZero) throws Problem {
    if (!Double.isFinite(value) || value < (allowZero ? 0 : 1) || value > 100_000 || Math.rint(value) != value)
      throw input(name + " must be a whole pixel count");
    return (int) value;
  }

  private static void checkOutputSize(int width, int height) throws Problem {
    if (width <= 0 || height <= 0 || width > 10_000 || height > 10_000 || (long) width * height > 25_000_000)
      throw input("output is limited to 25 megapixels and 10,000 pixels per side");
  }
}
